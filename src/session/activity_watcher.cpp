#include "session/activity_watcher.hpp"

#include <optional>
#include <utility>

#include "application/handled_exception.hpp"
#include "domain/contract.hpp"

namespace qvn::session {

ActivityWatcher::ActivityWatcher(Reader reader, Publisher publisher, Subscribers subscribers,
    std::shared_ptr<application::Diagnostics> diagnostics, ActivityTiming timing)
    : reader_(std::move(reader)), publisher_(std::move(publisher)), subscribers_(std::move(subscribers)),
      diagnostics_(std::move(diagnostics)), timing_(timing)
{
    QVN_EXPECTS(timing_.device_every > 0);
    worker_ = std::jthread([this](const std::stop_token& stop) { run(stop); });
}

ActivityWatcher::~ActivityWatcher() { stop(); }

void ActivityWatcher::wake()
{
    const std::scoped_lock lock(mutex_);
    woken_ = true;
    wake_.notify_all();
}

void ActivityWatcher::stop() noexcept
{
    if (!worker_.joinable()) { return; }
    worker_.request_stop();
    {
        const std::scoped_lock lock(mutex_);
        wake_.notify_all();
    }
    worker_.join();
}

void ActivityWatcher::run(const std::stop_token& stop)
{
    std::optional<ActivitySnapshot> baseline;
    unsigned tick = 0;
    std::unique_lock lock(mutex_);
    while (!stop.stop_requested()) {
        if (subscribers_() == 0) {
            baseline.reset();
            tick = 0;
            wake_.wait(lock, stop, [this] { return subscribers_() > 0; });
            continue;
        }
        woken_ = false;
        lock.unlock();
        try {
            auto reading = reader_(tick % timing_.device_every == 0 ? ActivityDepth::with_devices : ActivityDepth::without_devices);
            if (baseline) {
                if (!reading.devices) { reading.devices = baseline->devices; }
                for (const auto& body : ActivityDiff::between(*baseline, reading)) { publisher_(body); }
            }
            baseline = std::move(reading);
            ++tick;
        } catch (...) {
            diagnostics_->warning("activity.reading", "A reading of the session for the events failed: {}.", application::HandledException().text());
        }
        lock.lock();
        readings_.fetch_add(1, std::memory_order_relaxed);
        static_cast<void>(wake_.wait_for(lock, stop, timing_.period, [this] { return woken_; }));
    }
}

} // namespace qvn::session
