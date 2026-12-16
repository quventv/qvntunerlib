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

/// @brief Says whether the host was asked to scan at startup whatever it restored.
enum class Rescan {
    /// @brief A stored line-up is served as it is.
    unasked,
    /// @brief A stored line-up is served and replaced by a scan.
    asked,
};

/// @brief Names how the host meets its first scan.
enum class InitialScan {
    /// @brief The host starts no scan by itself; one comes when a client asks for it.
    none,
    /// @brief The host serves what it restored at once and scans on a worker of its own, which replaces the line-up when it completes.
    in_background,
    /// @brief The host scans before it serves, since it has nothing to serve.
    before_serving,
    /// @brief The host serves the line-up it restored and scans only when a client asks, so its tuner stays free for the viewers.
    serve_restored,
};

/// @brief Chooses how the host meets its first scan, from the way it was started and what it restored.
/// @details A child never scans unasked. A service or a console host that restored a line-up serves it and scans only when
/// asked to rescan: a scan holds the tuner for minutes, and no viewer could watch meanwhile. With nothing restored, a
/// console host scans before it serves and a service scans in the background.
class InitialScanChoice final {
public:
    /// @brief Makes the choice.
    /// @param mode How the host was started.
    /// @param origin How the line-up the host holds came to be: `restored` or `empty` at the start.
    /// @param rescan Whether a scan was asked for whatever the host restored.
    /// @return The way to meet the first scan.
    [[nodiscard]] constexpr InitialScan of(HostMode mode, application::LineupOrigin origin, Rescan rescan) const noexcept
    {
        const bool empty = origin == application::LineupOrigin::empty;
        const auto with_a_server_up = empty || rescan == Rescan::asked ? InitialScan::in_background : InitialScan::serve_restored;
        switch (mode) {
        case HostMode::child: return InitialScan::none;
        case HostMode::service: return with_a_server_up;
        case HostMode::console: return empty ? InitialScan::before_serving : with_a_server_up;
        }
        std::unreachable();
    }
};

} // namespace qvn::host