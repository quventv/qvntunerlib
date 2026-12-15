#pragma once

#include <atomic>
#include <chrono>
#include <stop_token>
#include <thread>

#include "application/steady_clock.hpp"

namespace qvn::testing {

/// @brief A monotonic clock whose waits take no real time: a pause moves it on by the step it was asked to wait.
/// @details For a component that sleeps between two reads of a source and measures how long it all took. A case that models a
/// read taking time moves the clock itself with `advance`; the component's own waits move it by their length, so what the
/// component does in a stated span happens at once, in the same order, and the case never sleeps. It is safe to read and
/// move from several threads, which share one reading.
class SimulatedSteadyClock final : public application::SteadyClock {
public:
    /// @brief Starts at an instant.
    /// @param start The first instant; a large value by default so a case may also look back.
    explicit SimulatedSteadyClock(time_point start = time_point(std::chrono::hours(1000))) noexcept : ticks_(start.time_since_epoch().count()) {}

    /// @inheritdoc
    [[nodiscard]] time_point now() const noexcept override { return time_point(time_point::duration(ticks_.load())); }

    /// @brief Moves the clock on.
    /// @param by How far; a negative duration is ignored, since the clock never goes back.
    void advance(std::chrono::milliseconds by) const noexcept
    {
        if (by <= std::chrono::milliseconds::zero()) { return; }
        ticks_.fetch_add(std::chrono::duration_cast<time_point::duration>(by).count());
    }

    /// @inheritdoc
    /// @details Moves the clock on by the step and yields the processor, so that a case running beside a waiter is not starved;
    /// a request to stop leaves the clock where it is.
    void pause(time_point, std::chrono::milliseconds step, std::stop_token stop) const override
    {
        if (!stop.stop_requested()) { advance(step); }
        std::this_thread::yield();
    }

private:
    mutable std::atomic<time_point::rep> ticks_;
};

} // namespace qvn::testing
