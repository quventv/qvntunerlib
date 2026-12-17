#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <stop_token>
#include <utility>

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
    void advance(std::chrono::milliseconds by)
    {
        if (by <= std::chrono::milliseconds::zero()) { return; }
        ticks_.fetch_add(std::chrono::duration_cast<time_point::duration>(by).count());
        { const std::scoped_lock lock(gate_); }
        moved_.notify_all();
    }

    /// @inheritdoc
    /// @details Returns once the clock reads later than `seen`, however long that takes in real time, or at a stop.
    void pause(time_point seen, std::chrono::milliseconds, std::stop_token stop) const override
    {
        std::unique_lock lock(gate_);
        ++pauses_;
        entered_.notify_all();
        moved_.wait(lock, std::move(stop), [&] { return now() > seen; });
    }

    /// @brief Counts the pauses callers have made on the clock so far.
    /// @return The count, which `until_paused` waits to reach.
    [[nodiscard]] std::size_t pauses() const
    {
        const std::scoped_lock lock(gate_);
        return pauses_;
    }

    /// @brief Waits until a caller has paused on the clock a number of times in all, so that a case moves the clock only when the
    /// caller is waiting for it.
    /// @param times How many pauses in all.
    /// @param limit The longest wait in real time.
    /// @return False when the pauses did not come in time.
    [[nodiscard]] bool until_paused(std::size_t times, std::chrono::milliseconds limit = std::chrono::seconds(5)) const
    {
        std::unique_lock lock(gate_);
        return entered_.wait_for(lock, limit, [&] { return pauses_ >= times; });
    }

private:
    /// @brief The ticks the clock reads.
    std::atomic<time_point::rep> ticks_;
    /// @brief Guards the pauses.
    mutable std::mutex gate_;
    /// @brief Signals that the clock moved.
    mutable std::condition_variable_any moved_;
    /// @brief Signals that a caller paused.
    mutable std::condition_variable_any entered_;
    /// @brief How many pauses callers made.
    mutable std::size_t pauses_ = 0;
};

} // namespace qvn::testing