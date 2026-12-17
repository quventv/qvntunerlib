#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <memory>
#include <optional>
#include <string_view>
#include <vector>

#include "application/carrier_grammar.hpp"
#include "application/carrier_plan.hpp"
#include "application/device_directory.hpp"
#include "application/channel_numbering.hpp"
#include "application/diagnostics.hpp"
#include "application/guide_refresh_job.hpp"
#include "application/guide_store.hpp"
#include "application/lineup.hpp"
#include "application/lineup_carriers.hpp"
#include "application/lineup_guide.hpp"
#include "application/logo_archive.hpp"
#include "application/multiplex_sharing.hpp"
#include "application/network_clock.hpp"
#include "application/probed_readings.hpp"
#include "application/scan_job.hpp"
#include "application/scan_use_case.hpp"
#include "application/sharing_guide_tuners.hpp"
#include "application/signal_board.hpp"
#include "application/signal_probe.hpp"
#include "application/teletext/lineup_teletext_pids.hpp"
#include "application/teletext/teletext_report_log.hpp"
#include "application/teletext/teletext_sessions.hpp"
#include "application/tuned_channel_streams.hpp"
#include "application/tuner_usage.hpp"
#include "application/wall_clock.hpp"
#include "qvntuner/session.hpp"
#include "session/activity_watcher.hpp"
#include "session/event_policy.hpp"
#include "session/lineup_restore.hpp"
#include "session/roles.hpp"
#include "session/scan_pause.hpp"
#include "session/session_dependencies.hpp"
#include "session/session_observation.hpp"
#include "session/session_scans.hpp"
#include "session/session_streams.hpp"
#include "session/stream_registry.hpp"
#include "session/stream_relay.hpp"
#include "session/teletext_events.hpp"

/// @brief Holds everything a session is made of, in the order it is made and the reverse of the order it is unmade.
struct qvntuner::Session::State {
    /// @brief The most guide events kept at once.
    static constexpr std::size_t most_guide_events = qvn::application::guide_event_capacity;

    /// @brief Composes the session.
    /// @param dependencies What it is made from; every required member must be set.
    /// @param options The options it was opened with.
    /// @param plan The plan a scan asks when none is named; it holds at least one carrier group.
    State(qvn::session::SessionDependencies dependencies, const Options& options, std::shared_ptr<const qvn::application::CarrierPlan> plan);

    /// @brief Stops the readers of the state, ends the subscriptions to events and to teletext, then every open stream, and unmakes the rest.
    ~State();

    State(const State&) = delete;
    State& operator=(const State&) = delete;

    /// @brief Starts the scan of the plan the session is configured with, which resumes an interrupted one.
    /// @return Nothing once under way, or the reason it did not start.
    [[nodiscard]] std::expected<void, Error> start_configured_scan();

    /// @brief Starts the scan of a plan of the table, which never resumes one.
    /// @param name The name of the plan.
    /// @return Nothing once under way, or the reason it did not start.
    [[nodiscard]] std::expected<void, Error> start_named_scan(std::string_view name);

    /// @brief Starts the scan of carriers a caller chose, each its own group in the order given, which never resumes one.
    /// @param chosen The checked carriers.
    /// @return Nothing once under way, or the reason it did not start.
    [[nodiscard]] std::expected<void, Error> start_chosen_carriers(const ChosenCarriers& chosen);

    /// @brief A plan a scan is started over and what the request that chose it named.
    struct ChosenPlan {
        /// @brief The plan, already made.
        std::shared_ptr<const qvn::application::CarrierPlan> plan;
        /// @brief What the request named.
        qvn::application::ScanSource source;
    };

    /// @brief Starts a scan and maps the reason it did not start; the one step every start ends with.
    /// @param chosen The plan to scan, already made, or nothing for the configured one.
    /// @return Nothing once under way, or the reason it did not start.
    [[nodiscard]] std::expected<void, Error> start_scan(std::optional<ChosenPlan> chosen);

    /// @brief Takes a use of the teletext session of a channel and maps the reason it was not opened.
    /// @param channel The number the line-up gives the channel.
    /// @return The use of the session, or the error that says why none was opened.
    [[nodiscard]] std::expected<qvn::application::teletext::TeletextLease, Error> open_teletext(std::uint32_t channel);

    /// @brief Starts a refresh of the guide and maps the reason it did not start.
    /// @return Nothing once under way, or the reason it did not start.
    [[nodiscard]] std::expected<void, Error> start_guide_refresh();

    /// @brief Reads the session at one instant, for the events.
    /// @param depth Whether to ask the machine for its devices.
    /// @return The snapshot.
    [[nodiscard]] qvn::session::ActivitySnapshot snapshot(qvn::session::ActivityDepth depth);

    /// @brief Receives the lines the session, the server and its frontends write.
    std::shared_ptr<qvn::application::Diagnostics> diagnostics;
    /// @brief Gives the instants the waits of the session end at.
    std::shared_ptr<const qvn::application::SteadyClock> clock;
    /// @brief The way of receiving.
    std::unique_ptr<qvn::application::TunerBackend> backend;
    /// @brief Keeps the line-up between runs.
    std::unique_ptr<qvn::application::LineupPersistence> persistence;
    /// @brief Receives the conditions worth knowing outside the process.
    std::unique_ptr<qvn::application::Telemetry> telemetry;
    /// @brief Makes the identifiers of recording leases.
    std::unique_ptr<qvn::application::RecordingLeaseIds> ids;
    /// @brief The plans a scan may ask.
    std::shared_ptr<const qvn::application::BandPlanRegistry> plans;
    /// @brief The plan a scan asks when none is named.
    std::shared_ptr<const qvn::application::CarrierPlan> default_plan;
    /// @brief The longest wait for a tuner to lock.
    std::chrono::milliseconds lock_wait;
    /// @brief The logos of the channels.
    qvn::application::LogoArchive logos;
    /// @brief Reads what a tuner can do, or null.
    std::unique_ptr<qvn::application::DeviceCapabilityProbe> probe;
    /// @brief Makes the SAT>IP frontends, or null.
    std::shared_ptr<const qvn::application::SatIpFrontendFactory> satip_frontends;
    /// @brief The line-up.
    qvn::application::Lineup lineup;
    /// @brief Who holds which tuner.
    qvn::application::MultiplexSharing sharing;
    /// @brief The events of the guide.
    qvn::application::GuideStore events;
    /// @brief The readings of the tuners.
    qvn::application::SignalBoard signal;
    /// @brief Gives the time of day.
    std::shared_ptr<const qvn::application::WallClock> wall;
    /// @brief Compares the local clock with the broadcast time.
    qvn::application::NetworkClock network{*wall, *diagnostics};
    /// @brief Makes the receptions.
    std::unique_ptr<qvn::application::ReceptionFactory> receptions;
    /// @brief Lists the devices of the machine.
    std::unique_ptr<qvn::application::DeviceInventory> inventory;
    /// @brief What the session does to learn what there is to watch; stopped before the streaming goes.
    qvn::session::SessionScans scanning;
    /// @brief What the session does to let someone watch; stopped before the scanning goes.
    qvn::session::SessionStreams streaming;
    /// @brief Counts the lines the log failed to write.
    std::function<std::uint64_t()> log_failures;
    /// @brief What the session shows; made after what it reads.
    qvn::session::SessionObservation observation;
    /// @brief The roles lent to the components built over the session.
    qvn::session::Roles roles;
};
