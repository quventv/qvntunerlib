#include "host/stop_deadline.hpp"

#include <utility>

namespace qvn::host {

namespace {

/// @brief The pause between two looks at the stop request and at the clock.
constexpr std::chrono::milliseconds poll{50};

/// @brief Gets the clock of the system.
/// @return The clock, which lives as long as the program.
const application::SteadyClock& system_clock() noexcept
{
    static const application::SystemSteadyClock clock;
    return clock;
}

} // namespace

StopDeadline::StopDeadline(std::function<bool()> stopping, std::function<void()> expired, std::chrono::milliseconds grace)
    : StopDeadline(std::move(stopping), std::move(expired), grace, system_clock())
{
}

StopDeadline::StopDeadline(std::function<bool()> stopping, std::function<void()> expired, std::chrono::milliseconds grace, const application::SteadyClock& clock)
    : watchdog_([stopping = std::move(stopping), expired = std::move(expired), grace, &clock](const std::stop_token& cancelled) {
        while (!cancelled.stop_requested() && !stopping()) {
            clock.pause(clock.now(), poll, cancelled);
        }
        const auto until = clock.now() + grace;
        while (!cancelled.stop_requested()) {
            const auto seen = clock.now();
            if (seen >= until) {
                if (!cancelled.stop_requested()) {
                    expired();
                }
                return;
            }
            clock.pause(seen, poll, cancelled);
        }
    }) {}

} // namespace qvn::host
