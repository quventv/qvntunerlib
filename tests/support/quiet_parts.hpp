#pragma once

#include "application/reception_parts.hpp"
#include "application/silent_diagnostics.hpp"
#include "application/time_observer.hpp"
#include "application/wall_clock.hpp"

namespace qvn::testing {

/// @brief Completes the store and the board a case holds into the parts of a reception that has no use for the time tables.
/// @details The observer takes every instant and keeps none, the clock is the system's and the diagnostics are taken by nobody.
class QuietParts final {
public:
    /// @brief Binds the parts.
    /// @param events The store the reception keeps events in; it outlives this object.
    /// @param signal The board the reception writes readings to; it outlives this object.
    QuietParts(application::GuideStore& events, application::SignalBoard& signal) noexcept
        : parts_{.events = events, .signal = signal, .time = time_, .clock = clock_, .diagnostics = diagnostics_} {}

    QuietParts(const QuietParts&) = delete;
    QuietParts& operator=(const QuietParts&) = delete;

    /// @brief Gets the parts.
    /// @return The parts, valid as long as this object.
    [[nodiscard]] const application::ReceptionParts& parts() const noexcept { return parts_; }

private:
    /// @brief The observer that takes every instant.
    application::IgnoredTime time_;
    /// @brief The clock of the system.
    application::SystemWallClock clock_;
    /// @brief The diagnostics nobody takes.
    application::SilentDiagnostics diagnostics_;
    /// @brief The parts.
    application::ReceptionParts parts_;
};

} // namespace qvn::testing
