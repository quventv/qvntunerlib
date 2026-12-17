#pragma once

#include <chrono>
#include <cstddef>
#include <utility>

#include "application/diagnostics.hpp"
#include "application/guide_refresh.hpp"
#include "application/scan_control.hpp"
#include "host/initial_scan.hpp"

namespace qvn::host {

/// @brief Says whether a host that serves an empty guide asks for its first refresh once its first scan ends.
enum class FirstRefresh {
    /// @brief The guide holds events, the read at start is skipped, the host is a child, or it scans before it serves.
    unwanted,
    /// @brief The guide holds no event, as after a long stop that left every restored event ended.
    wanted,
};

/// @brief Chooses whether a host asks for a first guide refresh.
class FirstRefreshChoice final {
public:
    /// @brief Makes the choice.
    /// @param initial How the host meets its first scan.
    /// @param events The events the guide holds at the start.
    /// @param listen The guide reading per carrier at start; zero skips it.
    /// @return `FirstRefresh::wanted` for an empty guide that a scan before serving does not read.
    [[nodiscard]] constexpr FirstRefresh of(InitialScan initial, std::size_t events, std::chrono::seconds listen) const noexcept
    {
        if (events != 0 || listen == std::chrono::seconds::zero()) { return FirstRefresh::unwanted; }
        switch (initial) {
        case InitialScan::in_background:
        case InitialScan::serve_restored: return FirstRefresh::wanted;
        case InitialScan::none:
        case InitialScan::before_serving: return FirstRefresh::unwanted;
        }
        std::unreachable();
    }
};

/// @brief Starts one guide refresh for a host that serves an empty guide, once no scan is running.
/// @details Asks again at the next poll, up to `most_attempts` times, when the worker could not be created; any other refusal ends the wait.
class FirstGuideRefresh final {
public:
    /// @brief The most starts asked for after a refusal that may pass.
    static constexpr unsigned most_attempts = 5;

    /// @brief Makes the object.
    /// @param scans Tells whether the scan still runs; it outlives this object.
    /// @param refresh Starts the refresh; it outlives this object.
    /// @param diagnostics Takes the line of the start or of its refusal; it outlives this object.
    /// @param wanted Whether a refresh is to be started.
    FirstGuideRefresh(const application::ScanStatusSource& scans, application::GuideRefreshControl& refresh, application::Diagnostics& diagnostics,
        FirstRefresh wanted) noexcept
        : scans_(scans), refresh_(refresh), diagnostics_(diagnostics), waiting_(wanted == FirstRefresh::wanted)
    {
    }

    /// @brief Starts the refresh when it is wanted and the scan is not running; does nothing otherwise.
    void poll();

private:
    /// @brief Tells whether the scan runs.
    const application::ScanStatusSource& scans_;
    /// @brief Starts the refresh.
    application::GuideRefreshControl& refresh_;
    /// @brief Takes the line of the start or of its refusal.
    application::Diagnostics& diagnostics_;
    /// @brief Whether the refresh is still to be started.
    bool waiting_;
    /// @brief How many starts were refused by a refusal that may pass.
    unsigned refused_ = 0;
};

} // namespace qvn::host