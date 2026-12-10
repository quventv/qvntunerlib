#pragma once

#include <memory>

#include <spdlog/logger.h>

#include "application/band_plan_registry.hpp"
#include "application/device_capability_probe.hpp"
#include "application/diagnostics.hpp"
#include "application/lineup_persistence.hpp"
#include "application/recording_lease_ids.hpp"
#include "application/steady_clock.hpp"
#include "application/telemetry.hpp"
#include "application/tuner_backend.hpp"
#include "session/not_null.hpp"

namespace qvn::session {

/// @brief Holds what a session is made from once its options have been read and the platform consulted.
/// @details `Session::open` fills it from the backend catalogue and the platform; a test fills it with doubles. A member
/// that is required cannot be null, so no later step asks whether it is there.
struct SessionDependencies {
    /// @brief The way of receiving.
    NotNull<std::unique_ptr<application::TunerBackend>> backend;
    /// @brief Keeps the line-up between runs; `DisabledLineupPersistence` keeps nothing.
    NotNull<std::unique_ptr<application::LineupPersistence>> persistence;
    /// @brief Receives the conditions worth knowing outside the process.
    NotNull<std::unique_ptr<application::Telemetry>> telemetry;
    /// @brief Makes the identifiers of recording leases.
    NotNull<std::unique_ptr<application::RecordingLeaseIds>> ids;
    /// @brief The plans a scan may ask.
    NotNull<std::shared_ptr<const application::BandPlanRegistry>> plans;
    /// @brief Receives the lines the session and the server write about their own life and their faults.
    NotNull<std::shared_ptr<application::Diagnostics>> diagnostics;
    /// @brief Receives the lines of the frontends, which write to a logger until they take the diagnostics port.
    NotNull<std::shared_ptr<spdlog::logger>> log;
    /// @brief Gives the instants the waits of the session end at.
    NotNull<std::shared_ptr<const application::SteadyClock>> clock;
    /// @brief Reads what a tuner can do; none where the platform has no probe.
    std::unique_ptr<application::DeviceCapabilityProbe> probe{};
};

} // namespace qvn::session
