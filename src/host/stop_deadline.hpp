#pragma once

#include <chrono>
#include <functional>
#include <thread>

#include "application/steady_clock.hpp"

namespace qvn::host {

/// @brief Bounds graceful teardown after a runner requests a stop.
class StopDeadline final {
public:
    /// @brief Starts a watchdog that expires only if teardown remains in progress, on the clock of the system.
    /// @param stopping Reports the runner's stop request; captured state outlives the watchdog.
    /// @param expired Handles a teardown that exceeded its grace period.
    /// @param grace Time allowed for graceful teardown.
    StopDeadline(std::function<bool()> stopping, std::function<void()> expired,
        std::chrono::milliseconds grace = std::chrono::milliseconds(4500));

    /// @brief Starts a watchdog that measures its grace on a given clock.
    /// @param stopping Reports the runner's stop request; captured state outlives the watchdog.
    /// @param expired Handles a teardown that exceeded its grace period.
    /// @param grace Time allowed for graceful teardown.
    /// @param clock Measures the grace; it outlives the watchdog.
    StopDeadline(std::function<bool()> stopping, std::function<void()> expired, std::chrono::milliseconds grace, const application::SteadyClock& clock);

private:
    /// @brief The thread that waits for the stop and then for the grace.
    std::jthread watchdog_;
};

} // namespace qvn::host
