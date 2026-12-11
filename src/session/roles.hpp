#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>

#include "application/band_plan_registry.hpp"
#include "application/carrier_plan.hpp"
#include "application/channel_streams.hpp"
#include "application/device_capability_probe.hpp"
#include "application/diagnostics.hpp"
#include "application/device_inventory.hpp"
#include "application/device_views.hpp"
#include "application/guide_refresh.hpp"
#include "application/guide_source.hpp"
#include "application/guide_store.hpp"
#include "application/lineup.hpp"
#include "application/logo_archive.hpp"
#include "application/multiplex_streams.hpp"
#include "application/network_clock.hpp"
#include "application/recording_leases.hpp"
#include "application/satip_frontend_factory.hpp"
#include "application/scan_control.hpp"
#include "application/signal_board.hpp"
#include "application/signal_probe.hpp"
#include "application/steady_clock.hpp"
#include "application/teletext/teletext_sessions.hpp"
#include "application/tuner_backend.hpp"
#include "application/tuner_usage.hpp"
#include "application/wall_clock.hpp"
#include "session/event_policy.hpp"

namespace qvn::session {

/// @brief Lends the roles of a session to the components built over it.
/// @details Every member is a reference or a pointer that borrows: a holder can use a role and cannot destroy or
/// replace one. The roles are valid for as long as their session lives, also after the session is moved.
struct Roles {
    /// @brief The guide as XMLTV.
    const application::GuideSource& guide;
    /// @brief The line-up.
    const application::Lineup& lineup;
    /// @brief Starts, stops and describes the scan of the configured plan.
    application::ScanControl& scan_control;
    /// @brief Starts the scan of a chosen plan.
    application::ScanPlanControl& scan_plans;
    /// @brief Describes where the scans stand.
    const application::ScanStatusSource& scan_status;
    /// @brief Opens a channel for a viewer.
    application::ChannelStreams& channels;
    /// @brief Holds tuners for recordings.
    application::RecordingLeases& recordings;
    /// @brief Opens whole multiplexes.
    application::MultiplexStreams& multiplexes;
    /// @brief The readings of the tuners.
    const application::SignalReadings& signal;
    /// @brief The tuners of the machine.
    const application::DeviceInventory& inventory;
    /// @brief Reads what a tuner can do, or null where the platform has no probe.
    const application::DeviceCapabilityProbe* probe;
    /// @brief Makes the SAT>IP frontends, or null where the session has none.
    const application::SatIpFrontendFactory* satip_frontends;
    /// @brief The teletext sessions, one for each channel in use.
    application::teletext::TeletextSessions& teletext;
    /// @brief The logos of the channels.
    application::LogoCatalogue& logos;
    /// @brief The plans a scan may ask.
    const application::BandPlanRegistry& plans;
    /// @brief The plan a scan asks when none is named.
    const application::CarrierPlan& carrier_plan;
    /// @brief The backend, for the number of its tuners.
    const application::TunerBackend& backend;
    /// @brief The port the session, the server and the frontends write their lines to.
    const std::shared_ptr<application::Diagnostics>& diagnostics;
    /// @brief The events of the guide, which a host may restore and save.
    application::GuideStore& events;
    /// @brief Compares the local clock with the broadcast time.
    const application::NetworkClock& network;
    /// @brief Says which events have ended.
    const application::WallClock& wall;
    /// @brief Measures the waits of the session.
    const application::SteadyClock& clock;
    /// @brief Starts, stops and describes the refresh of the guide.
    application::GuideRefreshControl& guide_refresh;
    /// @brief Counts the lines the log failed to write; empty where they are not counted.
    const std::function<std::uint64_t()>& log_failures;
    /// @brief The longest wait for a tuner to lock, which the estimate of a scan is made from.
    std::chrono::milliseconds lock_wait{};
    /// @brief The devices at positions that do not change, each with what it is doing.
    const application::DeviceViews& device_views;
    /// @brief What holds each tuner.
    const application::TunerUsageSource& usage;
    /// @brief Starts and stops the signal probe.
    application::ProbeControl& probes;
    /// @brief The bus the events of the session go through.
    SessionEventBus& event_bus;
};

} // namespace qvn::session
