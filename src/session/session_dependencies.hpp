#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>

#include "application/band_plan_registry.hpp"
#include "application/device_capability_probe.hpp"
#include "application/diagnostics.hpp"
#include "application/guide_refresh_job.hpp"
#include "application/lineup_persistence.hpp"
#include "application/logo_archive.hpp"
#include "application/recording_lease_ids.hpp"
#include "application/satip_frontend_factory.hpp"
#include "application/steady_clock.hpp"
#include "application/telemetry.hpp"
#include "application/tuned_channel_streams.hpp"
#include "application/tuner_backend.hpp"
#include "application/wall_clock.hpp"
#include "session/activity_watcher.hpp"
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
    /// @brief Receives the lines the session, the server and its frontends write.
    NotNull<std::shared_ptr<application::Diagnostics>> diagnostics;
    /// @brief Gives the instants the waits of the session end at.
    NotNull<std::shared_ptr<const application::SteadyClock>> clock;
    /// @brief Gives the time of day the guide tells which events are on the air and which have ended by.
    NotNull<std::shared_ptr<const application::WallClock>> wall;
    /// @brief Reads what a tuner can do; none where the platform has no probe.
    std::unique_ptr<application::DeviceCapabilityProbe> probe{};
    /// @brief Makes the SAT>IP frontends a server may serve; none where the build holds no SAT>IP frontend.
    std::shared_ptr<const application::SatIpFrontendFactory> satip_frontends{};
    /// @brief How long a refresh of the guide reads each carrier.
    std::chrono::milliseconds guide_dwell{application::GuideRefreshJob::Timing{}.dwell};
    /// @brief Keeps the images of the logos; none keeps them in memory until the session closes.
    std::unique_ptr<application::LogoStorage> logo_storage{};
    /// @brief Counts the lines the log failed to write, for the health of the native interface; empty where they are not counted.
    std::function<std::uint64_t()> log_failures{};
    /// @brief The paces at which the session is read for the events; a test shortens them so that no case waits for a real tick.
    ActivityTiming activity_timing{};
    /// @brief Reads the clock that decides when a lease nothing opens expires; empty reads the monotonic clock of the system.
    std::function<std::chrono::steady_clock::time_point()> lease_now{};
    /// @brief How long a lease nothing opens is kept; a test shortens it so that no case waits for a real minute.
    std::chrono::steady_clock::duration lease_grace = application::TunedChannelStreams::default_lease_grace;
};

} // namespace qvn::session
