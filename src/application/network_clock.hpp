#pragma once

#include <chrono>
#include <mutex>
#include <optional>

#include "application/diagnostics.hpp"
#include "application/time_observer.hpp"
#include "application/wall_clock.hpp"

namespace qvn::application {

/// @brief Describes how the local clock stood against the broadcast time when they were last compared.
struct ClockReading {
    /// @brief The skew beyond which the local clock is called wrong, on either side.
    static constexpr std::chrono::seconds tolerance{120};

    /// @brief The broadcast time minus the local time, positive when the local clock is behind.
    std::chrono::seconds skew;
    /// @brief The local instant of the comparison.
    std::chrono::sys_seconds observed;

    /// @brief Tells whether the local clock is wrong.
    /// @return `true` when the skew passes the tolerance in either direction.
    [[nodiscard]] constexpr bool suspect() const noexcept { return skew > tolerance || skew < -tolerance; }
};

/// @brief Compares the local clock with the time the multiplexes broadcast, and says when the local clock is wrong.
/// @details The guide trusts the local clock to say which events have ended; a clock that is hours off shows events that
/// are over and hides events that are on the air.
class NetworkClock final : public TimeObserver {
public:
    /// @brief Makes a clock with nothing compared yet.
    /// @param clock The local clock; it outlives this object.
    /// @param diagnostics Takes the lines of the comparison; it outlives this object.
    NetworkClock(const WallClock& clock, Diagnostics& diagnostics) noexcept : clock_(clock), diagnostics_(diagnostics) {}

    /// @brief Compares the local clock with a broadcast instant.
    /// @param network The instant a time table gave, in universal time.
    /// @details A trace line gives each comparison, an info line the first one and the return of a wrong clock to the
    /// right, and a warning the moment it turns wrong.
    void observe(std::chrono::sys_seconds network) noexcept override;

    /// @brief Gets the last comparison.
    /// @return The reading, or nothing before the first time table was read.
    /// @details The copy of the reading allocates nothing, so a refusal of the lock is all that could end it, as in observe.
    [[nodiscard]] std::optional<ClockReading> read() const noexcept;

private:
    const WallClock& clock_;
    Diagnostics& diagnostics_;
    /// @brief Guards the last comparison.
    mutable std::mutex mutex_;
    /// @brief The last comparison, or nothing before the first.
    std::optional<ClockReading> last_;
};

} // namespace qvn::application
