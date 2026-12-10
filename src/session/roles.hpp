#pragma once

#include <memory>

#include <spdlog/logger.h>

#include "application/band_plan_registry.hpp"
#include "application/carrier_plan.hpp"
#include "application/channel_streams.hpp"
#include "application/device_capability_probe.hpp"
#include "application/diagnostics.hpp"
#include "application/device_inventory.hpp"
#include "application/guide_source.hpp"
#include "application/lineup.hpp"
#include "application/multiplex_streams.hpp"
#include "application/recording_leases.hpp"
#include "application/scan_control.hpp"
#include "application/signal_board.hpp"
#include "application/tuner_backend.hpp"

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
    /// @brief The plans a scan may ask.
    const application::BandPlanRegistry& plans;
    /// @brief The plan a scan asks when none is named.
    const application::CarrierPlan& carrier_plan;
    /// @brief The backend, for the number of its tuners.
    const application::TunerBackend& backend;
    /// @brief The port the session and the server write their lines to.
    application::Diagnostics& diagnostics;
    /// @brief The logger of the session, for the frontends that write to a logger.
    const std::shared_ptr<spdlog::logger>& log;
};

} // namespace qvn::session
