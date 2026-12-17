#pragma once

#include <chrono>
#include <optional>

#include "application/monotonic_mark.hpp"

namespace qvn::application {

/// @brief Admits a bounded number of events in each window of time.
/// @details One thread drives a window.
class RateWindow final {
public:
    /// @brief The monotonic clock the window is told the time of.
    using Clock = std::chrono::steady_clock;

    /// @brief Makes a window that has admitted nothing.
    /// @param limit The events admitted in one window; zero admits none.
    /// @param length The length of a window; one that is not positive never starts again.
    constexpr RateWindow(unsigned limit, Clock::duration length) noexcept : limit_(limit), length_(length) {}

    /// @brief Counts one event against the window of the present instant.
    /// @param now The present instant.
    /// @return `true` if the event is within the limit; otherwise, `false`.
    [[nodiscard]] constexpr bool admit(Clock::time_point now) noexcept
    {
        if (!opened_ || (length_ > Clock::duration::zero() && opened_->elapsed(now) >= length_)) {
            opened_.emplace(now);
            admitted_ = 0;
        }
        if (admitted_ >= limit_) { return false; }
        ++admitted_;
        return true;
    }

    /// @brief Gets the events admitted in the window of the last event.
    /// @return Their number; one right after the event that opened a window.
    [[nodiscard]] constexpr unsigned admitted() const noexcept { return admitted_; }

private:
    /// @brief The events admitted in one window.
    unsigned limit_;
    /// @brief The length of a window.
    Clock::duration length_;
    /// @brief The instant the present window opened, or nothing before the first event.
    std::optional<MonotonicMark> opened_;
    /// @brief The events admitted in the present window.
    unsigned admitted_ = 0;
};

} // namespace qvn::application
