#pragma once

#include <chrono>
#include <functional>

#include "application/carrier_plan.hpp"
#include "application/channel_numbering.hpp"
#include "application/guide_refresh_job.hpp"
#include "application/guide_store.hpp"
#include "application/lineup.hpp"
#include "application/lineup_carriers.hpp"
#include "application/lineup_guide.hpp"
#include "application/multiplex_sharing.hpp"
#include "application/scan_job.hpp"
#include "application/scan_use_case.hpp"
#include "application/sharing_guide_tuners.hpp"
#include "application/signal_board.hpp"
#include "application/steady_clock.hpp"
#include "application/tuner_backend.hpp"
#include "session/lineup_restore.hpp"
#include "session/scan_pause.hpp"
#include "session/session_dependencies.hpp"

namespace qvn::session {

/// @brief What a session does to learn what there is to watch: the scan that builds the line-up and the refresh that fills the guide.
/// @details One role of the session, apart from streaming and from observation. It holds the line-up restore, the guide document, the
/// numbering, the pause of a scan, the scan, and the carriers, tuners and job of the refresh, and it asks the sharing for the tuners
/// it needs and no more.
///
/// Order of construction, which is the order of the members: the restore of the line-up first, since the scan reads its generation;
/// then the guide, the numbering and the pause; then the scan, which needs all three; then the refresh. Unmade in the reverse order,
/// after `stop` has asked the scan and the refresh to end and released the pause that a scan may be waiting in.
struct SessionScans {
    /// @brief How long a scan waits before it asks a busy tuner again.
    static constexpr std::chrono::seconds busy_wait{4};

    /// @brief What the role reads or changes; each outlives it.
    struct Sources {
        /// @brief The line-up the scan fills and the refresh reads.
        application::Lineup& lineup;
        /// @brief Who holds which tuner.
        application::MultiplexSharing& sharing;
        /// @brief The readings of the tuners, which a scan clears and a lock fills.
        application::SignalBoard& signal;
        /// @brief Where the line-up is kept.
        application::LineupPersistence& persistence;
        /// @brief Where the counts of a scan are reported.
        application::Telemetry& telemetry;
        /// @brief The plan a scan asks when none is named.
        const application::CarrierPlan& plan;
        /// @brief The tuners a scan asks for.
        const application::TunerBackend& backend;
        /// @brief Makes the receptions the refresh reads.
        application::ReceptionFactory& receptions;
        /// @brief The events of the guide the refresh fills.
        application::GuideStore& events;
        /// @brief Takes the lines of the role.
        application::Diagnostics& diagnostics;
        /// @brief The clock the pause and the refresh measure with.
        const application::SteadyClock& clock;
        /// @brief How long the refresh stays on a carrier.
        application::GuideRefreshJob::Timing refresh_timing;
    };

    /// @brief Restores the line-up and makes the scan and the refresh, which do nothing until asked.
    /// @param sources What the role reads or changes.
    explicit SessionScans(const Sources& sources);

    /// @brief Asks the scan and the refresh to end before the members that join their threads are unmade.
    ~SessionScans();

    SessionScans(const SessionScans&) = delete;
    SessionScans& operator=(const SessionScans&) = delete;

    /// @brief Asks the scan and the refresh to end and releases the pause a scan may be waiting in, without waiting for them.
    void stop() noexcept;

    /// @brief Puts the channels of the snapshot into the line-up.
    LineupRestore restore;
    /// @brief The guide document of the line-up.
    application::LineupGuide guide;
    /// @brief Numbers the channels of a scan.
    application::ChannelNumbering numbering;
    /// @brief The wait before a scan asks a busy tuner again.
    ScanPause pause;
    /// @brief Scans a plan and builds the line-up.
    application::ScanUseCase rescan;
    /// @brief Runs the scan on a thread of its own.
    application::ScanJob scans;
    /// @brief The carriers of the line-up, which the refresh reads.
    application::LineupCarriers carriers;
    /// @brief The tuners the refresh asks of the sharing.
    application::SharingGuideTuners guide_tuners;
    /// @brief Runs the refresh of the guide on a thread of its own.
    application::GuideRefreshJob guide_refresh;
};

} // namespace qvn::session