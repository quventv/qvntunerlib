#pragma once

#include <utility>

#include "application/lineup.hpp"

namespace qvn::host {

/// @brief Names the way the host was started.
enum class HostMode {
    /// @brief A person or a script started it and reads its standard streams.
    console,
    /// @brief The service manager of the platform started it.
    service,
    /// @brief Another program started it, watches it and asks for what it needs.
    child,
};

/// @brief Names how the host meets its first scan.
enum class InitialScan {
    /// @brief The host starts no scan by itself; one comes when a client asks for it.
    none,
    /// @brief The host serves what it restored at once and scans on a worker of its own, which replaces the line-up when it completes.
    in_background,
    /// @brief The host scans before it serves, since it has nothing to serve.
    before_serving,
};

/// @brief Chooses how the host meets its first scan, from the way it was started and what it restored.
/// @details A child never scans unasked. A service and a console host that restored a line-up serve it at once and scan in
/// the background, so a restart does not leave the clients without the channels they had. A console host with nothing
/// restored scans before it serves, and stops when the scan finds nothing.
class InitialScanChoice final {
public:
    /// @brief Makes the choice.
    /// @param mode How the host was started.
    /// @param origin How the line-up the host holds came to be: `restored` or `empty` at the start.
    /// @return The way to meet the first scan.
    [[nodiscard]] constexpr InitialScan of(HostMode mode, application::LineupOrigin origin) const noexcept
    {
        switch (mode) {
        case HostMode::child: return InitialScan::none;
        case HostMode::service: return InitialScan::in_background;
        case HostMode::console: return origin == application::LineupOrigin::empty ? InitialScan::before_serving : InitialScan::in_background;
        }
        std::unreachable();
    }
};

} // namespace qvn::host