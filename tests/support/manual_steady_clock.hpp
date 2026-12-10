#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>

#include "application/steady_clock.hpp"

namespace qvn::testing {

/// @brief A monotonic clock that a case moves by hand, safe to read from other threads while it is moved.
class ManualSteadyClock final : public application::SteadyClock {
public:
    /// @brief Starts at an instant.
    /// @param start The first instant; a large value by default so a case may also look back.
    explicit ManualSteadyClock(time_point start = time_point(std::chrono::hours(1000))) noexcept : ticks_(start.time_since_epoch().count()) {}

    /// @inheritdoc
    [[nodiscard]] time_point now() const noexcept override { return time_point(time_point::duration(ticks_.load())); }

    /// @brief Moves the clock on.
    /// @param by How far; a negative duration is ignored, since the clock never goes back.
    void advance(std::chrono::milliseconds by) noexcept
    {
        if (by > std::chrono::milliseconds::zero()) { ticks_.fetch_add(std::chrono::duration_cast<time_point::duration>(by).count()); }
    }

private:
    std::atomic<time_point::rep> ticks_;
};

} // namespace qvn::testing