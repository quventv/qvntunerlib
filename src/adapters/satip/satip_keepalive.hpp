#pragma once

#include <algorithm>
#include <chrono>

namespace qvn::adapters {

/// @brief Sets how often a SAT>IP session sends OPTIONS to stay alive, from the timeout its server stated.
/// @details RFC 2326 gives sixty seconds when the server states none; the pace is half the timeout, never below one second.
class KeepalivePace final {
public:
    /// @brief The timeout assumed when the server states none, in seconds.
    static constexpr unsigned unstated_timeout = 60;

    /// @brief Initializes the pace for a timeout.
    /// @param stated_seconds The timeout in the session header of SETUP; zero when the header carries none.
    constexpr explicit KeepalivePace(unsigned stated_seconds) noexcept
        : period_(std::chrono::seconds((std::max)(1u, (stated_seconds == 0 ? unstated_timeout : stated_seconds) / 2)))
    {
    }

    /// @brief Gets the time between two OPTIONS requests.
    /// @return Half the timeout, at least one second.
    [[nodiscard]] constexpr std::chrono::seconds period() const noexcept { return period_; }

private:
    std::chrono::seconds period_;
};

} // namespace qvn::adapters