#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>

#include "application/diagnostics.hpp"
#include "qvntuner/events.hpp"
#include "session/activity.hpp"

namespace qvn::session {

/// @brief The paces of the watcher of a session.
struct ActivityTiming {
    /// @brief How often the session is read while a subscription exists.
    std::chrono::milliseconds period{250};
    /// @brief The devices are asked of the machine once in this many readings, since enumerating them costs more than the rest.
    unsigned device_every = 8;
};

/// @brief Reads a session at a pace and publishes what changed, for as long as someone listens.
/// @details One thread does it. With no subscription it sleeps until woken, and drops what it knew, so the first reading after a
/// quiet time is a baseline that publishes nothing. A reading that fails is skipped and logged; the next one compares with the last
/// that worked. A reading that did not ask for the devices keeps the devices of the one before.
class ActivityWatcher final {
public:
    /// @brief Reads the session; it may ask the machine for its devices.
    using Reader = std::function<ActivitySnapshot(ActivityDepth depth)>;
    /// @brief Publishes one event.
    using Publisher = std::function<void(const qvntuner::EventBody&)>;
    /// @brief Counts the subscriptions that are served.
    using Subscribers = std::function<std::size_t()>;

    /// @brief Starts the watcher.
    /// @param reader Reads the session.
    /// @param publisher Publishes an event.
    /// @param subscribers Counts the subscriptions; the watcher sleeps while it says none.
    /// @param diagnostics Takes the lines about the watcher; not null.
    /// @param timing The paces; `device_every` is at least one.
    /// @pre `timing.device_every` is greater than zero.
    ActivityWatcher(Reader reader, Publisher publisher, Subscribers subscribers, std::shared_ptr<application::Diagnostics> diagnostics,
        ActivityTiming timing = ActivityTiming{});

    ActivityWatcher(const ActivityWatcher&) = delete;
    ActivityWatcher& operator=(const ActivityWatcher&) = delete;

    /// @brief Stops the watcher and waits for it.
    ~ActivityWatcher();

    /// @brief Wakes the watcher, which the bus of the events calls when a subscription is made, whoever made it.
    void wake();

    /// @brief Stops the watcher and waits for it; later calls do nothing.
    void stop() noexcept;

    /// @brief Counts the readings of the session the watcher has made, those that failed included.
    /// @details For diagnostics and tests; it only grows, and it is stale as soon as it is returned. A reading is counted once the
    /// watcher holds its lock again, so a wake made after the count is seen is never lost.
    /// @return The readings made since the watcher started.
    [[nodiscard]] std::size_t readings() const noexcept { return readings_.load(std::memory_order_relaxed); }

private:
    /// @brief Reads the session and publishes what changed until a stop is requested.
    /// @param stop The request to stop, which also ends a wait.
    void run(const std::stop_token& stop);

    Reader reader_;
    Publisher publisher_;
    Subscribers subscribers_;
    std::shared_ptr<application::Diagnostics> diagnostics_;
    ActivityTiming timing_;
    std::atomic<std::size_t> readings_{0};
    std::mutex mutex_;
    std::condition_variable_any wake_;
    // Set by a wake, cleared by the next reading.
    bool woken_ = false;
    std::jthread worker_;
};

} // namespace qvn::session
