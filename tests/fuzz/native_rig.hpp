#pragma once

#include <chrono>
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
    [[nodiscard]] std::chrono::sys_seconds now() const override { return std::chrono::sys_days(std::chrono::year(2026) / 12 / 7); }
};

/// @brief Starts a refresh on every second request and refuses the others, so that both answers are reached.
class AlternatingRefresh final : public application::GuideRefreshControl {
public:
    std::expected<void, application::GuideRefreshStartError> start() override
    {
        if (++starts_ % 2 == 0) { return {}; }
        return std::unexpected(application::GuideRefreshStartError::already_running);
    }
    void request_stop() noexcept override {}
    [[nodiscard]] application::GuideRefreshStatus status() const override { return {}; }

private:
    unsigned starts_ = 0;
};

/// @brief Reports one tuner on a viewer.
class OneTuner final : public application::TunerUsageSource {
public:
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
    std::expected<std::size_t, application::ProbeRefusal> start(std::shared_ptr<const domain::Multiplex>) override
    {
        if (++starts_ % 2 == 0) { return std::size_t{0}; }
        return std::unexpected(application::ProbeRefusal::tuner_busy);
    }
    void stop() noexcept override {}

private:
    unsigned starts_ = 0;
};

/// @brief Gives the passport of a bare device.
class BarePassport final : public application::DeviceCapabilityProbe {
public:
    [[nodiscard]] std::expected<application::DevicePassport, application::TunerError> probe(const application::TunerDevice&, std::size_t) const override
    {
        return qvn::testing::bare_passport();
    }
};

/// @brief Holds every collaborator of the nine groups of routes and a frontend that mounts them, as the host does.
struct NativeRig {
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

    std::shared_ptr<application::Diagnostics> quiet = std::make_shared<application::SilentDiagnostics>();
    Guide guide;
    Lineup lineup;
    application::LogoArchive logos = qvn::testing::memory_logos();
    Scans scans;
    Recordings recordings;
    application::SignalBoard signal{1};
    Devices devices;
    qvn::testing::RecordingTelemetry telemetry;
    application::GuideStore events{64, telemetry};
    StillWall wall;
    application::NetworkClock network{wall, *quiet};
    AlternatingRefresh refresh;
    OneTuner usage;
    AlternatingProbe probe_control;
    BarePassport passport;
    application::BandPlanRegistry registry = application::BandPlanRegistry::embedded();
    qvn::testing::ScriptedStreams streams;
    qvn::testing::FixedPids pids;
    application::teletext::SilentSessionObserver observer;
    application::SystemSteadyClock steady;
    application::teletext::TeletextSessions sessions{streams, pids, steady, qvn::testing::limits(), observer, *quiet};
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
    NativeApiFrontend frontend{guide, lineup, logos, scans, recordings, std::string(token), signal, devices, quiet, std::chrono::milliseconds::zero(), {}, groups};
    FrontendProbe probe{frontend};
};

} // namespace qvn::delivery::testing