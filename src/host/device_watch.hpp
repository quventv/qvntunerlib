#pragma once

#include <chrono>
#include <optional>

#include "application/device_views.hpp"
#include "application/steady_clock.hpp"

namespace qvn::host {

/// @brief Lists the devices at a period, so that a tuner that comes or goes is logged while no client asks.
class DeviceWatch final {
public:
    /// @brief The period of a host.
    static constexpr std::chrono::seconds default_period{30};

    /// @brief Makes the watch.
    /// @param devices Lists the devices and logs what changed; it outlives the watch.
    /// @param clock Measures the period; it outlives the watch.
    /// @param period The time between two listings.
    DeviceWatch(const application::DeviceViews& devices, const application::SteadyClock& clock,
        std::chrono::steady_clock::duration period = default_period) noexcept
        : devices_(devices), clock_(clock), period_(period)
    {
    }

    /// @brief Lists the devices when a period has passed since the last listing, and at the first call.
    void poll()
    {
        const auto now = clock_.now();
        if (due_ && now < *due_) { return; }
        due_ = now + period_;
        // The views log their own refusals.
        static_cast<void>(devices_.list());
    }

private:
    const application::DeviceViews& devices_;
    const application::SteadyClock& clock_;
    std::chrono::steady_clock::duration period_;
    std::optional<std::chrono::steady_clock::time_point> due_;
};

} // namespace qvn::host
