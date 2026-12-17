#pragma once

#include <chrono>
#include <optional>

#include "application/monotonic_mark.hpp"

namespace qvn::application {

/// @brief Decides when a reception that fell silent or lost its lock is given up.
/// @details A fade shorter than the patience keeps its viewers; one thread drives a watch.
class ReceptionWatch final {
public:
    /// @brief The monotonic clock the watch is told the time of.
    using Clock = std::chrono::steady_clock;

    /// @brief Starts watching a reception that has just locked.
    /// @param patience The longest silence or loss of lock that is waited out; a negative one counts as none.
    /// @param now The present instant.
    constexpr ReceptionWatch(Clock::duration patience, Clock::time_point now) noexcept
        : patience_(patience < Clock::duration::zero() ? Clock::duration::zero() : patience), heard_(now)
    {
    }

    /// @brief Records that packets arrived.
    /// @param now The present instant.
    constexpr void received(Clock::time_point now) noexcept { heard_ = MonotonicMark(now); }

    /// @brief Records a reading of the signal.
    /// @param locked Whether the tuner holds its carrier; an unavailable reading counts as unlocked.
    /// @param now The present instant.
    constexpr void sampled(bool locked, Clock::time_point now) noexcept
    {
        if (locked) {
            unlocked_since_.reset();
        } else if (!unlocked_since_) {
            unlocked_since_.emplace(now);
        }
    }

    /// @brief Determines whether the reception outlasted the patience without packets or without its lock.
    /// @param now The present instant.
    /// @return `true` if the reception is to be given up; otherwise, `false`.
    [[nodiscard]] constexpr bool lost(Clock::time_point now) const noexcept
    {
        return heard_.elapsed(now) > patience_ || (unlocked_since_ && unlocked_since_->elapsed(now) > patience_);
    }

private:
    /// @brief The longest silence or loss of lock that is waited out.
    Clock::duration patience_;
    /// @brief The instant packets last arrived.
    MonotonicMark heard_;
    /// @brief The instant the lock was first seen lost, or nothing while it holds.
    std::optional<MonotonicMark> unlocked_since_;
};

} // namespace qvn::application
