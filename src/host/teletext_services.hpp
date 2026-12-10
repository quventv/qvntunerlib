#pragma once

#include <memory>

#include <spdlog/logger.h>

#include "application/channel_streams.hpp"
#include "application/diagnostics.hpp"
#include "application/lineup_source.hpp"
#include "application/steady_clock.hpp"
#include "application/teletext/lineup_teletext_pids.hpp"
#include "application/teletext/teletext_report_log.hpp"
#include "application/teletext/teletext_sessions.hpp"
#include "delivery/native_api_frontend.hpp"
#include "delivery/teletext_routes.hpp"

namespace qvn::host {

/// @brief What the teletext of a host is made of: the sessions that read it, the PIDs and reports they use and the routes that serve it.
/// @details The host builds it once the channel streams and the line-up exist. Destroy it after the frontend that mounts its routes, and
/// before the streams its sessions open: its destructor stops every session.
class TeletextServices final {
public:
    /// @brief What the teletext reads from the host; every reference outlives the services and the pointers are shared.
    struct Parts {
        /// @brief Opens the stream of a channel for a session.
        application::ChannelStreams& streams;
        /// @brief The line-up whose programme maps name the teletext PIDs.
        const application::LineupSource& lineup;
        /// @brief Measures the idle time and the silence of the sessions.
        const application::SteadyClock& steady;
        /// @brief Takes the lines of the sessions, their reports and the routes' own port.
        std::shared_ptr<application::Diagnostics> diagnostics;
        /// @brief Takes the lines of the routes.
        std::shared_ptr<spdlog::logger> log;
    };

    /// @brief Sets the limits of the sessions and the times of the routes.
    struct Options {
        /// @brief The most sessions, the idle time and the waits of the sessions.
        application::teletext::TeletextSessionLimits limits;
        /// @brief The longest wait, the keep-alive and the seats of the routes.
        delivery::TeletextRouteTimes times;
    };

    /// @brief Makes the services with the default limits and times.
    /// @param parts What the teletext reads.
    /// @exception std::invalid_argument The diagnostics or the logger is null.
    explicit TeletextServices(const Parts& parts);

    /// @brief Makes the services.
    /// @param parts What the teletext reads.
    /// @param options The limits and times.
    /// @exception std::invalid_argument The diagnostics or the logger is null.
    TeletextServices(const Parts& parts, const Options& options);

    TeletextServices(const TeletextServices&) = delete;
    TeletextServices& operator=(const TeletextServices&) = delete;

    /// @brief Makes the group of teletext routes.
    /// @return The group, which holds a reference to these services.
    [[nodiscard]] delivery::NativeApiFrontend::RouteGroups routes();

private:
    Parts parts_;
    Options options_;
    application::teletext::LineupTeletextPids pids_;
    application::teletext::TeletextReportLog reports_;
    application::teletext::TeletextSessions sessions_;
};

} // namespace qvn::host