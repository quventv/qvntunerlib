#include "application/network_clock.hpp"

#include <utility>

namespace qvn::application {

void NetworkClock::observe(std::chrono::sys_seconds network) noexcept
{
    const auto local = clock_.now();
    const ClockReading reading{network - local, local};
    std::optional<ClockReading> before;
    {
        const std::scoped_lock lock(mutex_);
        before = std::exchange(last_, reading);
    }
    diagnostics_.trace("clock.compared", "The local clock stands {} seconds from the broadcast time.", reading.skew.count());
    if (!before) { diagnostics_.info("clock.first", "The first time table gave a skew of {} seconds.", reading.skew.count()); }
    const bool was_wrong = before && before->suspect();
    if (reading.suspect() && !was_wrong) {
        diagnostics_.warning("clock.skew", "The local clock differs from the broadcast time by {} seconds.", reading.skew.count());
    } else if (!reading.suspect() && was_wrong) {
        diagnostics_.info("clock.right", "The local clock is within {} seconds of the broadcast time again.", ClockReading::tolerance.count());
    }
}

std::optional<ClockReading> NetworkClock::read() const noexcept
{
    const std::scoped_lock lock(mutex_);
    return last_;
}

} // namespace qvn::application
