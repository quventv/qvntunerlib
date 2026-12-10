#pragma once

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <mutex>

#include "application/steady_clock.hpp"

namespace qvn::session {

/// @brief Lets a scan wait before it asks a busy tuner again, and lets a stop cut the wait short.
/// @details The end of a wait is read from the monotonic clock of the application, not from the clock of the condition
/// variable, so a test that moves a manual clock ends a wait without sleeping. The wait wakes at most every `poll` to read it.
class ScanPause final {
public:
    /// @brief The longest the wait sleeps before it reads the clock again.
    static constexpr std::chrono::milliseconds poll{10};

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

    /// @brief Counts the waits that have read their start from the clock and are still under way.
    /// @details A caller that moves a manual clock waits for this count first, so that a wait cannot read its start after the move.
    [[nodiscard]] std::size_t waiting() const;

private:
    std::chrono::milliseconds length_;
    const application::SteadyClock& clock_;
    mutable std::mutex mutex_;
    std::condition_variable woken_;
    std::uint64_t generation_ = 0;
    std::size_t waiting_ = 0;
};

} // namespace qvn::session
