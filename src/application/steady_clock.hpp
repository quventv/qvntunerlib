#pragma once

#include <chrono>

namespace qvn::application {

/// @brief Gives the present instant of a monotonic clock, for the waits and deadlines of a component.
/// @details A component that measures how long something lasted, or when a wait ends, asks this port and not the system, so a
/// test can move the instant at will. It is the monotonic counterpart of `WallClock`: its instants say how much time passed
/// between two readings and never what time it is.
class SteadyClock {
public:
    /// @brief The kind of instant the clock gives.
    using time_point = std::chrono::steady_clock::time_point;

    /// @brief Destroys the port.
    virtual ~SteadyClock() = default;

    /// @brief Gets the present instant.
    /// @return The instant; a later call never gives an earlier one.
    [[nodiscard]] virtual time_point now() const noexcept = 0;

protected:
    /// @brief Makes the base of a clock.
    SteadyClock() = default;

    /// @brief Copies the base of a clock.
    SteadyClock(const SteadyClock&) = default;

    /// @brief Assigns the base of a clock.
    SteadyClock& operator=(const SteadyClock&) = default;
};

/// @brief Reads the monotonic clock of the system.
class SystemSteadyClock final : public SteadyClock {
public:
    /// @inheritdoc
    [[nodiscard]] time_point now() const noexcept override { return std::chrono::steady_clock::now(); }
};

} // namespace qvn::application