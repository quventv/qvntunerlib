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
#include "domain/contract.hpp"
#include "qvntuner/events.hpp"
#include "session/activity.hpp"

namespace qvn::session {

/// @brief The paces of the watcher of a session, valid by construction, so that none can be made that the watcher would divide by.
class ActivityTiming final {
public:
    /// @brief Makes the usual paces: a reading every 250 milliseconds, and the devices asked once in eight readings.
    ActivityTiming() noexcept = default;

    /// @brief Makes paces.
    /// @param period How often the session is read while a subscription exists.
    /// @param device_every The devices are asked of the machine once in this many readings, since enumerating them costs more than the rest.
    /// @pre `period` is positive and `device_every` is at least one.
    ActivityTiming(std::chrono::milliseconds period, unsigned device_every) : period_(period), device_every_(device_every)
    {
        QVN_EXPECTS(period_ > std::chrono::milliseconds::zero() && device_every_ > 0);
    }

    /// @brief Gets how often the session is read while a subscription exists.
    /// @return The period, positive.
    [[nodiscard]] std::chrono::milliseconds period() const noexcept { return period_; }

    /// @brief Gets how many readings pass between two that ask the machine for its devices.
    /// @return The count, at least one.
    [[nodiscard]] unsigned device_every() const noexcept { return device_every_; }

private:
    /// @brief How often the session is read.
    std::chrono::milliseconds period_{250};
    /// @brief How many readings pass between two that ask for the devices.
    unsigned device_every_ = 8;
};

/// @brief Reads a session at a pace and publishes what changed, for as long as someone listens.
/// @details One thread does it. With no subscription it sleeps until woken, and drops what it knew, so the first reading after a
/// quiet time is a baseline that publishes nothing. A reading that fails is skipped and logged; the next one compares with the last
/// that worked. A reading that did not ask for the devices keeps the devices of the one before. A reading becomes the baseline before its
/// events are published, so a publisher that throws loses the rest of the events of that reading and repeats none of them.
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
    /// @param timing The paces.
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

    /// @brief Reads the session.
    Reader reader_;
    /// @brief Publishes an event.
    Publisher publisher_;
    /// @brief Counts the subscriptions.
    Subscribers subscribers_;
    /// @brief Takes the lines about the watcher.
    std::shared_ptr<application::Diagnostics> diagnostics_;
    /// @brief The paces.
    ActivityTiming timing_;
    /// @brief The readings made.
    std::atomic<std::size_t> readings_{0};
    /// @brief Guards the wake flag.
    std::mutex mutex_;
    /// @brief Signalled by a wake, a subscription or a stop.
    std::condition_variable_any wake_;
    /// @brief Set by a wake, cleared by the next reading.
    bool woken_ = false;
    /// @brief The thread that reads.
    std::jthread worker_;
};

} // namespace qvn::session
