#include "application/signal_probe.hpp"

#include <algorithm>
#include <utility>

#include "application/handled_exception.hpp"
#include "domain/contract.hpp"

namespace qvn::application {

namespace {

// The probe has no reader, so its fan-out keeps nothing.
constexpr std::size_t no_reader_capacity = 0;

} // namespace

SignalProbe::SignalProbe(MultiplexSharing& sharing, ReceptionFactory& reception, SignalBoard& signal, Diagnostics& diagnostics,
    const SteadyClock& clock, Timing timing)
    : sharing_(sharing), reception_(reception), signal_(signal), diagnostics_(diagnostics), clock_(clock), timing_(timing) {}

SignalProbe::~SignalProbe() { stop(); }

std::expected<std::size_t, ProbeRefusal> SignalProbe::start(std::shared_ptr<const domain::Multiplex> carrier)
{
    QVN_EXPECTS(carrier != nullptr);
    if (on_worker_thread()) {
        diagnostics_.debug("probe.reentrant", "A probe was refused: it was asked to start from its own thread.");
        return std::unexpected(Refusal::tuner_busy);
    }
    const std::scoped_lock control(control_);
    join_worker();
    auto lease = sharing_.reserve_for_probe();
    if (!lease) {
        diagnostics_.debug("probe.busy", "A probe was refused: every tuner is held.");
        return std::unexpected(Refusal::tuner_busy);
    }
    const std::size_t tuner = lease->tuner();
    // Made here, so that no stream is a refusal.
    auto packets = std::make_shared<PacketFanOut>(no_reader_capacity);
    auto stream = reception_.stream(tuner, *packets);
    if (!stream) {
        diagnostics_.warning("probe.stream", "A probe got no stream from the reception.");
        return std::unexpected(Refusal::thread_unavailable);
    }
    {
        const std::scoped_lock lock(mutex_);
        running_ = true;
        tuner_ = tuner;
        last_read_ = clock_.now();
    }
    stopping_ = std::stop_source{};
    try {
        worker_ = std::jthread([this, stop = stopping_.get_token(), held = std::move(*lease), carrier = std::move(carrier), packets = std::move(packets),
            reading = std::move(stream)]() mutable { run(stop, std::move(held), *carrier, std::move(reading)); });
    } catch (...) {
        const std::scoped_lock lock(mutex_);
        running_ = false;
        diagnostics_.warning("probe.thread", "The thread of a probe could not be made.");
        return std::unexpected(Refusal::thread_unavailable);
    }
    diagnostics_.info("probe.started", "A probe holds tuner {}.", tuner);
    return tuner;
}

void SignalProbe::stop() noexcept
{
    // Never wait for oneself or take a joiner's lock.
    if (on_worker_thread()) {
        stopping_.request_stop();
        return;
    }
    const std::scoped_lock control(control_);
    join_worker();
}

bool SignalProbe::on_worker_thread() const noexcept
{
    return worker_id_.load() == std::this_thread::get_id();
}

void SignalProbe::join_worker() noexcept
{
    if (!worker_.joinable()) { return; }
    stopping_.request_stop();
    worker_.join();
}

void SignalProbe::touch() noexcept
{
    const std::scoped_lock lock(mutex_);
    if (running_) { last_read_ = clock_.now(); }
}

std::optional<std::size_t> SignalProbe::tuner() const
{
    const std::scoped_lock lock(mutex_);
    return running_ ? std::optional<std::size_t>(tuner_) : std::nullopt;
}

bool SignalProbe::idle_for_too_long() const
{
    const std::scoped_lock lock(mutex_);
    return clock_.now() - last_read_ >= timing_.idle;
}

void SignalProbe::finish(std::size_t tuner, Lease<ProbeClaim> lease)
{
    signal_.clear(tuner);
    // Free the tuner before reporting the probe stopped.
    {
        const Lease<ProbeClaim> released = std::move(lease);
    }
    const std::scoped_lock lock(mutex_);
    running_ = false;
}

void SignalProbe::run(const std::stop_token& stop, Lease<ProbeClaim> lease, const domain::Multiplex& carrier, std::unique_ptr<MultiplexStream> stream)
{
    const std::size_t tuner = lease.tuner();
    worker_id_.store(std::this_thread::get_id());
    try {
        bool tuned = false;
        auto next_try = clock_.now();
        while (!stop.stop_requested()) {
            if (lease.revoked()) {
                diagnostics_.debug("probe.revoked", "The tuner was taken from a probe.");
                break;
            }
            if (idle_for_too_long()) {
                diagnostics_.info("probe.idle", "A probe ended: nobody read the signal.");
                break;
            }
            const auto now = clock_.now();
            if (!tuned && now >= next_try) {
                const auto started = stream->start(carrier);
                if (started) {
                    tuned = true;
                    diagnostics_.debug("probe.locked", "A probe locked on tuner {}.", tuner);
                } else {
                    signal_.publish(tuner, SignalReading{});
                    next_try = clock_.now() + timing_.retry;
                    diagnostics_.debug("probe.unlocked", "A probe did not lock: {}.", code_of(started.error()));
                }
            }
            clock_.pause(now, timing_.poll, stop);
        }
        stream->stop();
    } catch (...) {
        diagnostics_.warning("probe.fault", "A probe ended on a fault: {}.", HandledException().text());
    }
    finish(tuner, std::move(lease));
    worker_id_.store(std::thread::id{});
    diagnostics_.debug("probe.stopped", "A probe gave up tuner {}.", tuner);
}

} // namespace qvn::application
