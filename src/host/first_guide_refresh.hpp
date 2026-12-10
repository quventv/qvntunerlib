#pragma once

#include "application/diagnostics.hpp"
#include "application/guide_refresh.hpp"
#include "application/scan_control.hpp"

namespace qvn::host {

/// @brief Says whether a host that serves an empty guide asks for its first refresh once its first scan ends.
enum class FirstRefresh {
    /// @brief The guide holds events, or the host scanned before it served and listened to the guide itself.
    unwanted,
    /// @brief The guide holds no event, as after a long stop that left every restored event ended.
    wanted,
};

/// @brief Starts one guide refresh when the first scan of a host that restored an empty guide has ended.
/// @details The refresh is the one `POST /api/v1/guide/refresh` starts, which gives its tuner to a viewer or a recording the moment
/// one asks. It is started once, whatever the scan found, and never again by this object. A scan that was refused did not run: the
/// refusal is named in the log and nothing is started, since a refresh would hold the tuner and answer `tuner.busy` to the scan that
/// is asked next in place of the refusal. The host calls `poll` while it waits for its stop.
class FirstGuideRefresh final {
public:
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
    /// @details The refresh starts at the first call after the scan ends, so it is late by at most the step of the wait the host
    /// calls this in: 200 milliseconds in `main`, the step it also stops on.
    void poll();

private:
    const application::ScanStatusSource& scans_;
    application::GuideRefreshControl& refresh_;
    application::Diagnostics& diagnostics_;
    bool waiting_;
};

} // namespace qvn::host