#pragma once

#include <chrono>
#include <cstddef>
#include <functional>
#include <memory>

#include "application/lineup.hpp"
#include "application/multiplex_sharing.hpp"
#include "application/recording_lease_ids.hpp"
#include "application/steady_clock.hpp"
#include "application/teletext/lineup_teletext_pids.hpp"
#include "application/teletext/teletext_report_log.hpp"
#include "application/teletext/teletext_sessions.hpp"
#include "application/tuned_channel_streams.hpp"
#include "session/session_dependencies.hpp"
#include "session/stream_registry.hpp"
#include "session/teletext_events.hpp"

namespace qvn::session {

/// @brief What a session does to let someone watch: the channels it opens for viewers, the recordings it holds, the teletext it reads from
/// them and the registry that ends every stream when the session goes.
/// @details One role of the session, apart from scanning and from observation.
///
/// Order of construction, which is the order of the members: the opener of channels first; then the sources of teletext, which read the
/// line-up; then the teletext sessions, which open channels through the opener; then the subscriptions to teletext, each of which holds
/// a use of a session; then the registry of streams. Unmade in the reverse order. The state ends the subscriptions first, with
/// `end_subscriptions`, since a subscription holds a session, and closes the streams last, with `close_streams`.
struct SessionStreams {
    /// @brief The bytes a viewer may leave unread before it is cut off.
    static constexpr std::size_t viewer_backlog_bytes = std::size_t{8} * 1024 * 1024;

    /// @brief What the role reads; each outlives it.
    struct Sources {
        /// @brief The line-up whose channels are opened.
        application::Lineup& lineup;
        /// @brief Who holds which tuner.
        application::MultiplexSharing& sharing;
        /// @brief Makes the receptions and the filters of the streams.
        application::ReceptionFactory& receptions;
        /// @brief Makes the identifiers of the recordings.
        application::RecordingLeaseIds& ids;
        /// @brief The clock the teletext measures with.
        const application::SteadyClock& clock;
        /// @brief Takes the lines of the role.
        application::Diagnostics& diagnostics;
        /// @brief Reads the clock of the leases; empty reads the monotonic clock of the system.
        std::function<std::chrono::steady_clock::time_point()> lease_now{};
        /// @brief How long a lease nothing opens is kept.
        std::chrono::steady_clock::duration lease_grace = application::TunedChannelStreams::default_lease_grace;
    };

    /// @brief Makes the opener, the teletext and the registry.
    /// @param sources What the role reads.
    explicit SessionStreams(const Sources& sources);

    SessionStreams(const SessionStreams&) = delete;
    SessionStreams& operator=(const SessionStreams&) = delete;

    /// @brief Ends every subscription to teletext and waits for them, which frees the sessions they hold.
    void end_subscriptions() noexcept { teletext_subscriptions.close(); }

    /// @brief Stops the opener from telling the relay of the leases anything and ends the thread that retires them, which the relay
    /// and the bus of the observation must not outlive.
    void retire_opener() noexcept { streams.retire(); }

    /// @brief Ends every stream a viewer holds, so that each read gives the end of its source.
    void close_streams() noexcept { registry->close_all(); }

    /// @brief Opens the channels for viewers and holds the recordings.
    application::TunedChannelStreams streams;
    /// @brief The packet identifiers of the teletext of each channel, read from the line-up.
    application::teletext::LineupTeletextPids teletext_pids;
    /// @brief Takes the reports of the teletext sessions.
    application::teletext::TeletextReportLog teletext_reports;
    /// @brief The teletext sessions, one for each channel in use.
    application::teletext::TeletextSessions teletext;
    /// @brief The subscriptions to teletext.
    TeletextSubscriptions teletext_subscriptions;
    /// @brief Ends every stream when the session goes.
    std::shared_ptr<StreamRegistry> registry = std::make_shared<StreamRegistry>();
};

} // namespace qvn::session