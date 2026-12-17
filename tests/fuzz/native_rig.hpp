#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <string>
#include <vector>

#include "../application/teletext_session_fakes.hpp"
#include "../support/device_passport_fixtures.hpp"
#include "../support/memory_logos.hpp"
#include "../support/recording_telemetry.hpp"
#include "application/band_plan_registry.hpp"
#include "application/device_capability_probe.hpp"
#include "application/guide_refresh.hpp"
#include "application/guide_store.hpp"
#include "application/network_clock.hpp"
#include "application/signal_probe.hpp"
#include "application/silent_diagnostics.hpp"
#include "application/teletext/teletext_sessions.hpp"
#include "application/tuner_usage.hpp"
#include "application/wall_clock.hpp"
#include "delivery/device_routes.hpp"
#include "delivery/guide_refresh_routes.hpp"
#include "delivery/guide_routes.hpp"
#include "delivery/logo_routes.hpp"
#include "delivery/native_api_frontend.hpp"
#include "delivery/plan_routes.hpp"
#include "delivery/probe_routes.hpp"
#include "delivery/service_routes.hpp"
#include "delivery/teletext_routes.hpp"
#include "delivery/tuner_routes.hpp"
#include "frontend_probe.hpp"
#include "frontend_roles.hpp"

namespace qvn::delivery::testing {

/// @brief Reads one instant that never moves.
class StillWall final : public application::WallClock {
public:
    /// @inheritdoc
    [[nodiscard]] std::chrono::sys_seconds now() const override { return std::chrono::sys_days(std::chrono::year(2026) / 12 / 7); }
};

/// @brief Starts a refresh on every second request and refuses the others, so that both answers are reached.
class AlternatingRefresh final : public application::GuideRefreshControl {
public:
    /// @inheritdoc
    std::expected<void, application::GuideRefreshStartError> start() override
    {
        if (++starts_ % 2 == 0) { return {}; }
        return std::unexpected(application::GuideRefreshStartError::already_running);
    }
    /// @inheritdoc
    void request_stop() noexcept override {}
    /// @inheritdoc
    [[nodiscard]] application::GuideRefreshStatus status() const override { return {}; }

private:
    /// @brief How many starts were asked.
    unsigned starts_ = 0;
};

/// @brief Reports one tuner on a viewer.
class OneTuner final : public application::TunerUsageSource {
public:
    /// @inheritdoc
    [[nodiscard]] std::vector<application::TunerUsage> read() const override
    {
        application::TunerUsage usage;
        usage.use = application::TunerUseKind::viewing;
        usage.channel = 1;
        usage.viewers = 1;
        return {usage};
    }
};

/// @brief Starts a probe on every second request and refuses the others, so that both answers are reached.
class AlternatingProbe final : public application::ProbeControl {
public:
    /// @inheritdoc
    std::expected<std::size_t, application::ProbeRefusal> start(std::shared_ptr<const domain::Multiplex>) override
    {
        if (++starts_ % 2 == 0) { return std::size_t{0}; }
        return std::unexpected(application::ProbeRefusal::tuner_busy);
    }
    /// @inheritdoc
    void stop() noexcept override {}

private:
    /// @brief How many starts were asked.
    unsigned starts_ = 0;
};

/// @brief Gives the passport of a bare device.
class BarePassport final : public application::DeviceCapabilityProbe {
public:
    /// @inheritdoc
    [[nodiscard]] std::expected<application::DevicePassport, application::TunerError> probe(const application::TunerDevice&, std::size_t) const override
    {
        return qvn::testing::bare_passport();
    }
};

/// @brief Holds every collaborator of the nine groups of routes and a frontend that mounts them, as the host does.
struct NativeRig {
    /// @brief Makes the rig, the teletext of the channel 1 on a PID and three events in the guide.
    NativeRig()
    {
        pids.pids = {{1, qvn::testing::teletext_pid}};
        for (std::uint16_t event = 1; event <= 3; ++event) {
            const auto start = std::chrono::sys_days(std::chrono::year(2026) / 12 / 7) + std::chrono::hours(event);
            static_cast<void>(events.put(application::GuideEvent{1, 1, domain::ServiceId(1), event, start, std::chrono::hours(1), "T", {}}, start - std::chrono::hours(2)));
        }
    }

    NativeRig(const NativeRig&) = delete;
    NativeRig& operator=(const NativeRig&) = delete;

    /// @brief Takes the lines and drops them.
    std::shared_ptr<application::Diagnostics> quiet = std::make_shared<application::SilentDiagnostics>();
    /// @brief The guide the frontend reads.
    Guide guide;
    /// @brief The line-up the frontend reads.
    Lineup lineup;
    /// @brief The logos the frontend reads.
    application::LogoArchive logos = qvn::testing::memory_logos();
    /// @brief The scans the frontend controls.
    Scans scans;
    /// @brief The recording leases the frontend serves.
    Recordings recordings;
    /// @brief The signal the frontend reads.
    application::SignalBoard signal{1};
    /// @brief The devices the frontend lists.
    Devices devices;
    /// @brief Takes the telemetry of the guide.
    qvn::testing::RecordingTelemetry telemetry;
    /// @brief The events of the guide.
    application::GuideStore events{64, telemetry};
    /// @brief The clock of the guide.
    StillWall wall;
    /// @brief The comparison of the clock with the network.
    application::NetworkClock network{wall, *quiet};
    /// @brief The refresh of the guide.
    AlternatingRefresh refresh;
    /// @brief The usage of the tuners.
    OneTuner usage;
    /// @brief The signal probe.
    AlternatingProbe probe_control;
    /// @brief The passport of a device.
    BarePassport passport;
    /// @brief The band plans.
    application::BandPlanRegistry registry = application::BandPlanRegistry::embedded();
    /// @brief The streams the teletext sessions open.
    qvn::testing::ScriptedStreams streams;
    /// @brief The PID of the teletext of each channel.
    qvn::testing::FixedPids pids;
    /// @brief Takes the reports of the teletext sessions.
    application::teletext::SilentSessionObserver observer;
    /// @brief The clock of the teletext sessions.
    application::SystemSteadyClock steady;
    /// @brief The teletext sessions.
    application::teletext::TeletextSessions sessions{streams, pids, steady, qvn::testing::limits(), observer, *quiet};
    /// @brief The nine groups of routes.
    NativeApiFrontend::RouteGroups groups{
        std::make_shared<ServiceRoutes>(lineup, logos, quiet),
        std::make_shared<LogoRoutes>(lineup, logos, quiet),
        std::make_shared<GuideRoutes>(lineup, events, network, wall, quiet),
        std::make_shared<GuideRefreshRoutes>(refresh, quiet),
        std::make_shared<PlanRoutes>(registry, std::chrono::milliseconds(8000), quiet),
        std::make_shared<TunerRoutes>(usage, quiet),
        std::make_shared<ProbeRoutes>(probe_control, quiet),
        std::make_shared<DeviceRoutes>(devices, passport, quiet),
        std::make_shared<TeletextRoutes>(sessions, quiet, TeletextRouteTimes{.longest_wait = std::chrono::milliseconds(5), .keep_alive = std::chrono::milliseconds::zero()})};
    /// @brief The frontend that mounts them.
    NativeApiFrontend frontend{guide, lineup, logos, scans, recordings, std::string(token), signal, devices, quiet, std::chrono::milliseconds::zero(), {}, groups};
    /// @brief The probe that runs requests through the frontend.
    FrontendProbe probe{frontend};
};

} // namespace qvn::delivery::testing