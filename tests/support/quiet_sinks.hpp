#pragma once

#include "application/reception_sinks.hpp"
#include "application/time_observer.hpp"
#include "application/wall_clock.hpp"

namespace qvn::testing {

/// @brief Completes the store and the board a case holds into the sinks of a reception that has no use for the time tables.
/// @details The observer takes every instant and keeps none, and the clock is the system's.
class QuietSinks final {
public:
    /// @brief Binds the sinks.
    /// @param events The store the reception keeps events in; it outlives this object.
    /// @param signal The board the reception writes readings to; it outlives this object.
    QuietSinks(application::GuideStore& events, application::SignalBoard& signal) noexcept
        : sinks_{.events = events, .signal = signal, .time = time_, .clock = clock_} {}

    QuietSinks(const QuietSinks&) = delete;
    QuietSinks& operator=(const QuietSinks&) = delete;

    /// @brief Gets the sinks.
    /// @return The sinks, valid as long as this object.
    [[nodiscard]] const application::ReceptionSinks& sinks() const noexcept { return sinks_; }

private:
    application::IgnoredTime time_;
    application::SystemWallClock clock_;
    application::ReceptionSinks sinks_;
};

} // namespace qvn::testing
