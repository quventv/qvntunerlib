#include "application/guide_refresh_job.hpp"

#include <algorithm>
#include <utility>

#include "application/packet_fan_out.hpp"

namespace qvn::application {

namespace {

constexpr std::size_t unread_packets_allowed = 1024 * 1024;

}

GuideRefreshJob::GuideRefreshJob(const CarrierSource& carriers, GuideTunerSource& tuners, ReceptionFactory& reception, const GuideStore& store,
    Telemetry& telemetry)
    : GuideRefreshJob(carriers, tuners, reception, store, telemetry, Timing{})
{
}

GuideRefreshJob::GuideRefreshJob(const CarrierSource& carriers, GuideTunerSource& tuners, ReceptionFactory& reception, const GuideStore& store,
    Telemetry& telemetry, Timing timing)
    : carriers_(carriers), tuners_(tuners), reception_(reception), store_(store), telemetry_(telemetry), timing_(timing)
{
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
    tune_reported_.clear();
    try {
        worker_ = std::jthread([this, carriers = std::move(carriers)](std::stop_token stop) mutable { run(stop, std::move(carriers)); });
    } catch (...) {
        status_.running = false;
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
    try {
        for (const auto& carrier : carriers) {
            if (stop.stop_requested()) { break; }
            count(visit(stop, *carrier));
        }
        finish(stop.stop_requested() ? GuideRefreshOutcome::interrupted : GuideRefreshOutcome::completed);
    } catch (...) {
        report(TelemetryLevel::error, "guide.refresh", "A guide refresh failed.");
        finish(GuideRefreshOutcome::interrupted);
    }
}

GuideRefreshJob::Visit GuideRefreshJob::visit(std::stop_token stop, const domain::Multiplex& carrier)
{
    std::unique_ptr<GuideTunerLease> lease;
    const auto deadline = std::chrono::steady_clock::now() + timing_.patience;
    for (;;) {
        auto taken = tuners_.reserve();
        if (taken) {
            lease = std::move(*taken);
            break;
        }
        if (stop.stop_requested() || std::chrono::steady_clock::now() >= deadline || wait(stop, timing_.poll, nullptr) == Waited::stopped) {
            return Visit::skipped;
        }
    }
    PacketFanOut packets(unread_packets_allowed);
    const auto stream = reception_.stream(lease->tuner(), packets);
    if (const auto started = stream->start(carrier); !started) {
        if (!tune_reported_.test_and_set()) {
            report(TelemetryLevel::warning, "guide.refresh_tune", "A carrier did not lock for a guide refresh.");
        }
        return Visit::skipped;
    }
    const auto waited = wait(stop, timing_.dwell, lease.get());
    stream->stop();
    return waited == Waited::revoked ? Visit::skipped : Visit::read;
}

GuideRefreshJob::Waited GuideRefreshJob::wait(std::stop_token stop, std::chrono::milliseconds time, const GuideTunerLease* lease)
{
    std::unique_lock lock(mutex_);
    const auto until = std::chrono::steady_clock::now() + time;
    for (;;) {
        if (stop.stop_requested()) { return Waited::stopped; }
        if (lease && lease->revoked()) { return Waited::revoked; }
        const auto now = std::chrono::steady_clock::now();
        if (now >= until) { return Waited::elapsed; }
        const auto slice = (std::min)(timing_.poll, std::chrono::duration_cast<std::chrono::milliseconds>(until - now) + std::chrono::milliseconds(1));
        wake_.wait_for(lock, stop, slice, [] { return false; });
    }
}

void GuideRefreshJob::count(Visit visit)
{
    const std::scoped_lock lock(mutex_);
    if (visit == Visit::read) { ++status_.visited; } else { ++status_.skipped; }
}

void GuideRefreshJob::report(TelemetryLevel level, std::string_view site, std::string_view message) noexcept
{
    try { telemetry_.report(level, site, message); } catch (...) {}
}

void GuideRefreshJob::finish(GuideRefreshOutcome outcome)
{
    const std::scoped_lock lock(mutex_);
    status_.running = false;
    status_.outcome = outcome;
}

} // namespace qvn::application
