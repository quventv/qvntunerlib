#pragma once

#include <chrono>

namespace qvn::application {

/// @brief Marks an instant of the monotonic clock and measures the time since it.
class MonotonicMark final {
public:
    /// @brief The monotonic clock the mark is told the time of.
    using Clock = std::chrono::steady_clock;

    /// @brief Marks an instant.
    /// @param at The instant.
    constexpr explicit MonotonicMark(Clock::time_point at) noexcept : at_(at) {}

    /// @brief Gets the time from the mark to an instant.
    /// @param now The instant.
    /// @return The span; zero for an instant at or before the mark, the longest span where the difference exceeds it.
    [[nodiscard]] constexpr Clock::duration elapsed(Clock::time_point now) const noexcept
    {
        if (now <= at_) { return Clock::duration::zero(); }
        const auto from = at_.time_since_epoch();
        if (from < Clock::duration::zero() && now.time_since_epoch() > (Clock::duration::max)() + from) {
            return (Clock::duration::max)();
        }
        return now - at_;
    }

private:
    Clock::time_point at_;
};

} // namespace qvn::application
