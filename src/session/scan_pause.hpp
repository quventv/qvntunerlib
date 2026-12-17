#pragma once

#include <chrono>
#include <cstddef>
#include <mutex>
#include <stop_token>
#include <vector>

#include "application/steady_clock.hpp"

namespace qvn::session {

/// @brief Lets a scan wait before it asks a busy tuner again, and lets a stop cut the wait short.
/// @details The wait is a pause of the monotonic clock of the application, which a manual clock ends when it is moved and a
/// system clock ends after the step, so a test that moves a clock ends a wait without sleeping. A wake is a request to stop
/// that each wait under way carries.
class ScanPause final {
public:
    /// @brief Makes the pause.
    /// @param length How long a wait lasts when nothing wakes it.
    /// @param clock The clock the end of a wait is read from; it outlives the pause.
    ScanPause(std::chrono::milliseconds length, const application::SteadyClock& clock) noexcept : length_(length), clock_(clock) {}

    /// @brief Waits for the length of the pause, or until `wake` is called.
    /// @details A wake that came before the wait began does not end it.
    void wait();

    /// @brief Waits as `wait` does; a scan holds the pause as the callable that waits before it asks a busy tuner again.
    void operator()() { wait(); }

    /// @brief Ends every wait under way.
    void wake() noexcept;

    /// @brief Ends every wait under way and every wait to come, for good.
    /// @details A session that is being destroyed calls it, so a scan that has checked its stop and has not yet begun to wait does not
    /// hold the destruction for the length of the pause.
    void close() noexcept;

    /// @brief Counts the waits that have read their start from the clock and are still under way.
    /// @details A caller that moves a manual clock waits for this count first, so that a wait cannot read its start after the move.
    [[nodiscard]] std::size_t waiting() const;

private:
    /// @brief Takes a wait out of the pause when its scope ends, however it ends.
    class Leave;

    /// @brief Ends every wait under way; the caller holds the mutex.
    void end_all() noexcept;

    /// @brief How long a wait lasts when nothing wakes it.
    std::chrono::milliseconds length_;
    /// @brief The clock the end of a wait is read from.
    const application::SteadyClock& clock_;
    /// @brief Guards the waits and the flag.
    mutable std::mutex mutex_;
    /// @brief Whether the pause was closed.
    bool closed_ = false;
    /// @brief The stop sources of the waits under way; each wait owns its own.
    std::vector<std::stop_source*> under_way_;
};

} // namespace qvn::session