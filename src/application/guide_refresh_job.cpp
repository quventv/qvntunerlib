#include "application/guide_refresh_job.hpp"

#include <algorithm>
#include <condition_variable>
#include <mutex>
#include <string>
#include <utility>

#include "application/handled_exception.hpp"
#include "application/packet_fan_out.hpp"
#include "domain/contract.hpp"

namespace qvn::application {

namespace {

/// @brief The capacity of the fan-out a refresh gives its stream: nobody subscribes, as the events reach the guide through
/// the reader the stream owns, so the fan-out holds nothing and the figure is never reached.
constexpr std::size_t no_reader_capacity = 0;

/// @brief Sleeps for at most a step, and not at all once a stop is requested; a request made meanwhile ends the sleep.
/// @param stop The request to stop.
/// @param step The longest sleep.
void sleep_unless_stopped(const std::stop_token& stop, std::chrono::milliseconds step)
{
    std::mutex gate;
    std::condition_variable woken;
    const std::stop_callback wake(stop, [&] {
        // Taking the gate orders the wake after the check below.
        { const std::scoped_lock lock(gate); }
        woken.notify_all();
    });
    std::unique_lock lock(gate);
    if (!stop.stop_requested()) { woken.wait_for(lock, step); }
}

} // namespace

GuideRefreshJob::GuideRefreshJob(const CarrierSource& carriers, GuideTunerSource& tuners, ReceptionFactory& reception, const GuideStore& store,
    Diagnostics& diagnostics, const SteadyClock& clock)
    : GuideRefreshJob(carriers, tuners, reception, store, diagnostics, clock, Timing{})
{
}

GuideRefreshJob::GuideRefreshJob(const CarrierSource& carriers, GuideTunerSource& tuners, ReceptionFactory& reception, const GuideStore& store,
    Diagnostics& diagnostics, const SteadyClock& clock, Timing timing)
    : carriers_(carriers), tuners_(tuners), reception_(reception), store_(store), diagnostics_(diagnostics), clock_(clock), timing_(timing)
{
    QVN_EXPECTS(timing_.poll > std::chrono::milliseconds::zero());
}

GuideRefreshJob::~GuideRefreshJob()
{
    worker_.request_stop();
}

std::expected<void, GuideRefreshStartError> GuideRefreshJob::start()
{
    std::unique_lock lock(mutex_);
    const auto refuse = [this](GuideRefreshStartError error) {
        status_.start_refusal = error;
        diagnostics_.info("guide.refresh_refused", "A guide refresh was not started: {}.", code_of(error));
        return std::unexpected(error);
    };
    if (status_.running) { return refuse(GuideRefreshStartError::already_running); }
    auto carriers = carriers_.carriers();
    if (carriers.empty()) { return refuse(GuideRefreshStartError::empty_lineup); }
    if (worker_.joinable()) { worker_.join(); }
    const auto previous = status_.outcome;
    status_ = GuideRefreshStatus{};
    status_.running = true;
    status_.total = carriers.size();
    status_.outcome = previous;
    given_up_ = GivenUp{};
    try {
        worker_ = std::jthread([this, carriers = std::move(carriers)](std::stop_token stop) mutable { run(stop, std::move(carriers)); });
    } catch (...) {
        status_.running = false;
        diagnostics_.error("guide.refresh_worker", "The worker of a guide refresh could not be created: {}.", HandledException().text());
        return refuse(GuideRefreshStartError::worker_unavailable);
    }
    return {};
}

void GuideRefreshJob::request_stop() noexcept
{
    const std::scoped_lock lock(mutex_);
    worker_.request_stop();
}

GuideRefreshStatus GuideRefreshJob::status() const
{
    std::unique_lock lock(mutex_);
    auto current = status_;
    lock.unlock();
    current.events = store_.size();
    return current;
}

void GuideRefreshJob::run(std::stop_token stop, std::vector<std::shared_ptr<const domain::Multiplex>> carriers)
{
    diagnostics_.info("guide.refresh", "A guide refresh of {} carriers began.", carriers.size());
    auto outcome = GuideRefreshOutcome::completed;
    try {
        for (const auto& carrier : carriers) {
            if (stop.stop_requested()) { break; }
            count(visit(stop, *carrier));
        }
        if (stop.stop_requested()) { outcome = GuideRefreshOutcome::interrupted; }
    } catch (...) {
        outcome = GuideRefreshOutcome::failed;
        diagnostics_.error("guide.refresh_failed", "A guide refresh failed: {}.", HandledException().text());
    }
    finish(outcome);
    summarize(outcome);
}

GuideRefreshJob::Visit GuideRefreshJob::visit(std::stop_token stop, const domain::Multiplex& carrier)
{
    const auto lease = reserved(stop);
    if (lease) { return read(stop, carrier, **lease); }
    switch (lease.error()) {
    case NoTuner::stopped: return Visit::stopped;
    case NoTuner::patience: return Visit::skipped;
    }
    std::unreachable();
}

std::expected<std::unique_ptr<GuideTunerLease>, GuideRefreshJob::NoTuner> GuideRefreshJob::reserved(std::stop_token stop)
{
    const auto deadline = clock_.now() + timing_.patience;
    for (;;) {
        auto taken = tuners_.reserve();
        if (taken) {
            diagnostics_.debug("guide.refresh_tuner", "Tuner {} was taken for a carrier.", (*taken)->tuner());
            return std::move(*taken);
        }
        if (stop.stop_requested()) { return std::unexpected(NoTuner::stopped); }
        if (clock_.now() >= deadline) {
            diagnostics_.debug("guide.refresh_patience", "No tuner came free in time; the carrier is given up.");
            return std::unexpected(NoTuner::patience);
        }
        diagnostics_.trace("guide.refresh_wait", "Every tuner is held; asking again.");
        if (wait(stop, timing_.poll, nullptr) == Waited::stopped) { return std::unexpected(NoTuner::stopped); }
    }
}

GuideRefreshJob::Visit GuideRefreshJob::read(std::stop_token stop, const domain::Multiplex& carrier, const GuideTunerLease& lease)
{
    try {
        PacketFanOut packets(no_reader_capacity);
        const auto stream = reception_.stream(lease.tuner(), packets);
        if (const auto started = stream->start(carrier); !started) {
            diagnostics_.debug("guide.refresh_lock", "A carrier did not lock: {}.", code_of(started.error()));
            return Visit::unlocked;
        }
        const auto waited = wait(stop, timing_.dwell, &lease);
        stream->stop();
        switch (waited) {
        case Waited::elapsed: return Visit::read;
        case Waited::stopped: return Visit::stopped;
        case Waited::revoked:
            diagnostics_.debug("guide.refresh_revoked", "The tuner was taken away from a carrier.");
            return Visit::skipped;
        }
        std::unreachable();
    } catch (...) {
        diagnostics_.warning("guide.refresh_carrier", "A carrier was given up on a fault: {}.", HandledException().text());
        return Visit::faulted;
    }
}

GuideRefreshJob::Waited GuideRefreshJob::wait(std::stop_token stop, std::chrono::milliseconds time, const GuideTunerLease* lease) const
{
    const auto until = clock_.now() + time;
    for (;;) {
        if (stop.stop_requested()) { return Waited::stopped; }
        if (lease && lease->revoked()) { return Waited::revoked; }
        const auto now = clock_.now();
        if (now >= until) { return Waited::elapsed; }
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(until - now) + std::chrono::milliseconds(1);
        sleep_unless_stopped(stop, (std::min)(timing_.poll, left));
    }
}

void GuideRefreshJob::count(Visit how)
{
    const std::scoped_lock lock(mutex_);
    switch (how) {
    case Visit::read: ++status_.visited; return;
    case Visit::skipped: ++status_.skipped; return;
    case Visit::unlocked: ++status_.skipped; ++given_up_.unlocked; return;
    case Visit::faulted: ++status_.skipped; ++given_up_.faulted; return;
    case Visit::stopped: return;
    }
    std::unreachable();
}

void GuideRefreshJob::finish(GuideRefreshOutcome outcome)
{
    const std::scoped_lock lock(mutex_);
    status_.running = false;
    status_.outcome = outcome;
}

void GuideRefreshJob::summarize(GuideRefreshOutcome outcome)
{
    const auto current = status();
    std::unique_lock lock(mutex_);
    const auto given_up = given_up_;
    lock.unlock();
    diagnostics_.info("guide.refresh_end", "A guide refresh ended {}: {} of {} carriers read, {} given up, {} events held.", code_of(outcome),
        current.visited, current.total, current.skipped, current.events);
    if (given_up.unlocked != 0 || given_up.faulted != 0) {
        diagnostics_.warning("guide.refresh_gave_up", "A guide refresh gave up {} carriers that did not lock and {} that failed.", given_up.unlocked, given_up.faulted);
    }
}

} // namespace qvn::application
