#include "application/network_clock.hpp"

#include <cstdlib>

namespace qvn::application {

void NetworkClock::observe(std::chrono::sys_seconds network, std::chrono::sys_seconds local) noexcept
{
    try {
        const auto skew = std::chrono::duration_cast<std::chrono::seconds>(network - local);
        const bool suspect = skew > tolerance || skew < -tolerance;
        bool turned = false;
        {
            const std::scoped_lock lock(mutex_);
            turned = suspect && !last_.suspect;
            last_ = ClockReading{true, skew, local, suspect};
        }
        if (turned) { telemetry_.report(TelemetryLevel::warning, "clock.skew", "The local clock differs from the broadcast time."); }
    } catch (...) {
        // A comparison that cannot be made leaves the last one in place.
    }
}

ClockReading NetworkClock::read() const
{
    const std::scoped_lock lock(mutex_);
    return last_;
}

} // namespace qvn::application
