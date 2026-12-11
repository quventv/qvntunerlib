#include "application/signal_probe.hpp"

#include <algorithm>
#include <utility>

#include "application/handled_exception.hpp"

namespace qvn::application {

namespace {

// The probe has no reader, so its fan-out keeps nothing.
constexpr std::size_t no_reader_capacity = 0;

} // namespace

SignalProbe::SignalProbe(MultiplexSharing& sharing, ReceptionFactory& reception, SignalBoard& signal, Diagnostics& diagnostics,
    const SteadyClock& clock, Timing timing)
    : sharing_(sharing), reception_(reception), signal_(signal), diagnostics_(diagnostics), clock_(clock), timing_(timing) {}

SignalProbe::~SignalProbe() { stop(); }

std::expected<std::size_t, SignalProbe::Refusal> SignalProbe::start(std::shared_ptr<const domain::Multiplex> carrier)
{
    const std::scoped_lock control(control_);
    join_worker();
    auto lease = sharing_.reserve_for_probe();
    if (!lease) {
        diagnostics_.debug("probe.busy", "A probe was refused: every tuner is held.");
        return std::unexpected(Refusal::tuner_busy);
    }
    const std::size_t tuner = lease->tuner();
    {
        const std::scoped_lock lock(mutex_);
        running_ = true;
        tuner_ = tuner;
        last_read_ = clock_.now();
    }
    try {
        worker_ = std::jthread([this, held = std::move(*lease), carrier = std::move(carrier)](const std::stop_token& stop) mutable {
            run(stop, std::move(held), *carrier);
        });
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
    const std::scoped_lock control(control_);
    join_worker();
}

void SignalProbe::join_worker() noexcept
{
    try {
        if (!worker_.joinable()) { return; }
        worker_.request_stop();
        worker_.join();
    } catch (...) {
        diagnostics_.warning("probe.stop_fault", "A probe could not be joined: {}.", HandledException().text());
    }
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
    // The tuner is free before the probe says it no longer runs.
    {
        const Lease<ProbeClaim> released = std::move(lease);
    }
    const std::scoped_lock lock(mutex_);
    running_ = false;
}

void SignalProbe::run(const std::stop_token& stop, Lease<ProbeClaim> lease, const domain::Multiplex& carrier)
{
    const std::size_t tuner = lease.tuner();
    try {
        PacketFanOut packets(no_reader_capacity);
        const auto stream = reception_.stream(tuner, packets);
        if (!stream) { diagnostics_.warning("probe.stream", "A probe got no stream from the reception."); }
        bool tuned = false;
        auto next_try = clock_.now();
        while (stream && !stop.stop_requested()) {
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
        if (stream) { stream->stop(); }
    } catch (...) {
        diagnostics_.warning("probe.fault", "A probe ended on a fault: {}.", HandledException().text());
    }
    finish(tuner, std::move(lease));
    diagnostics_.debug("probe.stopped", "A probe gave up tuner {}.", tuner);
}

} // namespace qvn::application
