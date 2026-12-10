#pragma once

#include <memory>

#include <spdlog/logger.h>

#include "application/band_plan_registry.hpp"
#include "application/device_capability_probe.hpp"
#include "application/lineup_persistence.hpp"
#include "application/recording_lease_ids.hpp"
#include "application/telemetry.hpp"
#include "application/tuner_backend.hpp"

namespace qvn::session {

/// @brief Holds what a session is made from once its options have been read and the platform consulted.
/// @details `Session::open` fills it from the backend catalogue and the platform; a test fills it with doubles.
struct SessionDependencies {
    /// @brief The way of receiving. Required.
    std::unique_ptr<application::TunerBackend> backend;
    /// @brief Keeps the line-up between runs. Required; `DisabledLineupPersistence` keeps nothing.
    std::unique_ptr<application::LineupPersistence> persistence;
    /// @brief Receives the conditions worth knowing outside the process. Required.
    std::unique_ptr<application::Telemetry> telemetry;
    /// @brief Makes the identifiers of recording leases. Required.
    std::unique_ptr<application::RecordingLeaseIds> ids;
    /// @brief The plans a scan may ask. Required.
    std::shared_ptr<const application::BandPlanRegistry> plans;
    /// @brief Reads what a tuner can do; none where the platform has no probe.
    std::unique_ptr<application::DeviceCapabilityProbe> probe;
    /// @brief Receives the lines of the library. Required.
    std::shared_ptr<spdlog::logger> log;
};

} // namespace qvn::session
