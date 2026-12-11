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
#include "application/diagnostics.hpp"
#include "application/channel_numbering.hpp"
#include "application/guide_refresh_job.hpp"
#include "application/guide_store.hpp"
#include "application/lineup.hpp"
#include "application/lineup_carriers.hpp"
#include "application/lineup_guide.hpp"
#include "application/logo_archive.hpp"
#include "application/multiplex_sharing.hpp"
#include "application/network_clock.hpp"
#include "application/scan_job.hpp"
#include "application/scan_use_case.hpp"
#include "application/sharing_guide_tuners.hpp"
#include "application/signal_board.hpp"
#include "application/probed_readings.hpp"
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
#include "session/stream_registry.hpp"
#include "session/stream_relay.hpp"
#include "session/teletext_events.hpp"

/// @brief Holds everything a session is made of, in the order it is made and the reverse of the order it is unmade.
struct qvntuner::Session::State {
    /// @brief The most guide events kept at once.
    static constexpr std::size_t most_guide_events = qvn::application::guide_event_capacity;
    /// @brief The bytes a viewer may leave unread before it is cut off.
    static constexpr std::size_t viewer_backlog_bytes = std::size_t{8} * 1024 * 1024;
    /// @brief How long a scan waits before it asks a busy tuner again.
    static constexpr std::chrono::seconds busy_wait{4};
    /// @brief The most subscriptions to events a session serves at once.
    static constexpr std::size_t subscription_limit = 64;
    /// @brief The events the queue of a subscription holds before it overflows.
    static constexpr std::size_t subscription_queue = 64;

    /// @brief Composes the session.
    /// @param dependencies What it is made from; every required member must be set.
    /// @param options The options it was opened with.
    /// @param plan The plan a scan asks when none is named; it holds at least one carrier group.
    State(qvn::session::SessionDependencies dependencies, const Options& options, std::shared_ptr<const qvn::application::CarrierPlan> plan);

    /// @brief Ends every open stream, then unmakes the rest.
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

    /// @brief Ends the subscriptions to teletext, which hold uses of the teletext sessions, before the members they rely on are destroyed.
    ~State();

    /// @brief Starts a refresh of the guide and maps the reason it did not start.
    /// @return Nothing once under way, or the reason it did not start.
    [[nodiscard]] std::expected<void, Error> start_guide_refresh();

    /// @brief Lists the devices with their positions, states and connections, merging what the machine lists now into the roster.
    /// @return The devices, or the reason the machine could not be asked.
    [[nodiscard]] std::expected<std::vector<qvntuner::Device>, Error> device_list();

    /// @brief Reads what holds each tuner.
    /// @return One entry for each tuner.
    [[nodiscard]] std::vector<qvntuner::TunerOccupancy> tuner_list() const;

    /// @brief Reads the session at one instant, for the events.
    /// @param with_devices Whether to ask the machine for its devices.
    /// @return The snapshot.
    [[nodiscard]] qvn::session::ActivitySnapshot snapshot(bool with_devices);


    std::shared_ptr<qvn::application::Diagnostics> diagnostics;
    std::shared_ptr<const qvn::application::SteadyClock> clock;
    std::unique_ptr<qvn::application::TunerBackend> backend;
    std::unique_ptr<qvn::application::LineupPersistence> persistence;
    std::unique_ptr<qvn::application::Telemetry> telemetry;
    std::unique_ptr<qvn::application::RecordingLeaseIds> ids;
    std::shared_ptr<const qvn::application::BandPlanRegistry> plans;
    std::shared_ptr<const qvn::application::CarrierPlan> default_plan;
    std::chrono::milliseconds lock_wait;
    qvn::application::LogoArchive logos;
    std::unique_ptr<qvn::application::DeviceCapabilityProbe> probe;
    std::shared_ptr<const qvn::application::SatIpFrontendFactory> satip_frontends;
    qvn::application::Lineup lineup;
    // Restores before the scan job reads its generation.
    qvn::session::LineupRestore restore{lineup, *persistence};
    qvn::application::MultiplexSharing sharing;
    qvn::application::GuideStore events;
    qvn::application::SignalBoard signal;
    std::shared_ptr<const qvn::application::WallClock> wall;
    qvn::application::NetworkClock network{*wall, *diagnostics};
    std::unique_ptr<qvn::application::ReceptionFactory> receptions;
    std::unique_ptr<qvn::application::DeviceInventory> inventory;
    qvn::application::DeviceDirectory directory{*inventory, sharing, signal};
    qvn::session::SessionEventBus event_bus{diagnostics, subscription_limit, subscription_queue};
    qvn::session::StreamRelay relay{event_bus, directory};
    qvn::application::LineupGuide guide;
    qvn::application::ChannelNumbering numbering;
    qvn::session::ScanPause pause{busy_wait, *clock};
    qvn::application::ScanUseCase rescan;
    qvn::application::ScanJob scans;
    qvn::application::TunedChannelStreams streams;
    qvn::application::TunerUsageReader usage{sharing, streams, directory};
    qvn::application::SignalProbe probes{sharing, *receptions, signal, *diagnostics, *clock};
    // Unmade before the streams its sessions hold.
    qvn::application::teletext::LineupTeletextPids teletext_pids{lineup};
    qvn::application::teletext::TeletextReportLog teletext_reports{*diagnostics};
    qvn::application::teletext::TeletextSessions teletext;
    // Ended before the teletext sessions go: a subscription holds a use of one.
    qvn::session::TeletextSubscriptions teletext_subscriptions;
    qvn::application::ProbedReadings probed{signal, probes};
    // Unmade before the reception, the sharing and the store.
    qvn::application::LineupCarriers carriers{lineup};
    qvn::application::SharingGuideTuners guide_tuners{sharing};
    qvn::application::GuideRefreshJob guide_refresh;
    std::function<std::uint64_t()> log_failures;
    std::shared_ptr<qvn::session::StreamRegistry> registry = std::make_shared<qvn::session::StreamRegistry>();
    qvn::session::Roles roles;
    // Declared last: it reads the members above and is stopped before they are unmade.
    qvn::session::ActivityWatcher watcher;
};
