#include <expected>
#include <iterator>
#include <format>
#include <memory>
#include <optional>
#include <utility>

#include "delivery/device_routes.hpp"
#include "delivery/guide_refresh_routes.hpp"
#include "delivery/guide_routes.hpp"
#include "delivery/hdhomerun_discovery_responder.hpp"
#include "delivery/hdhomerun_frontend.hpp"
#include "delivery/logo_routes.hpp"
#include "delivery/native_api_frontend.hpp"
#include "delivery/probe_routes.hpp"
#include "delivery/scan_desk.hpp"
#include "delivery/plan_routes.hpp"
#include "delivery/service_routes.hpp"
#include "delivery/tuner_routes.hpp"
#include "domain/contract.hpp"
#include "qvntuner/server.hpp"
#include "server/announced_tuners.hpp"
#include "server/event_routes.hpp"
#include "server/frontend_refusal.hpp"
#include "server/satip_service.hpp"
#include "server/start_requirements.hpp"
#include "server/teletext_services.hpp"
#include "session/fault_boundary.hpp"
#include "session/session_access.hpp"

namespace qvntuner {

namespace {

/// @brief Makes the groups of routes the native interface serves beside its own: the line-up, the guide and its refresh, the tuners,
/// the signal probe, the events, the passports of the devices where the platform reads them, and the teletext. It is the one place
/// the groups are composed.
/// @param roles The roles of the session.
/// @param teletext The teletext services, whose group is made once.
qvn::delivery::NativeApiFrontend::RouteGroups groups_of(const qvn::session::Roles& roles, qvn::server::TeletextServices& teletext,
    const std::shared_ptr<qvn::server::EventRoutes>& events)
{
    qvn::delivery::NativeApiFrontend::RouteGroups groups{
        std::make_shared<qvn::delivery::ServiceRoutes>(roles.lineup, roles.logos, roles.diagnostics),
        std::make_shared<qvn::delivery::LogoRoutes>(roles.lineup, roles.logos, roles.diagnostics),
        std::make_shared<qvn::delivery::GuideRoutes>(roles.lineup, roles.events, roles.network, roles.wall, roles.diagnostics),
        std::make_shared<qvn::delivery::GuideRefreshRoutes>(roles.guide_refresh, roles.diagnostics),
        std::make_shared<qvn::delivery::PlanRoutes>(roles.plans, roles.lock_wait, roles.diagnostics),
        std::make_shared<qvn::delivery::TunerRoutes>(roles.usage, roles.diagnostics),
        std::make_shared<qvn::delivery::ProbeRoutes>(roles.probes, roles.diagnostics),
        events};
    if (roles.probe != nullptr) { groups.push_back(std::make_shared<qvn::delivery::DeviceRoutes>(roles.device_views, *roles.probe, roles.diagnostics)); }
    auto teletext_groups = teletext.routes();
    groups.insert(groups.end(), std::make_move_iterator(teletext_groups.begin()), std::make_move_iterator(teletext_groups.end()));
    return groups;
}

qvn::delivery::DeviceIdentity identity_of(const qvn::session::Roles& roles, const ServerOptions& options)
{
    return {.device_id = std::format("{:08X}", options.device_id), .friendly_name = options.name, .base_url = "", .tuner_count = roles.backend.tuners()};
}

} // namespace

struct Server::State {
    State(SessionAccess::Hold session, const ServerOptions& options, AnnouncedTuners announced)
        : held(std::move(session)),
          roles(*held.roles),
          tuners(announced),
          teletext({roles.teletext, roles.diagnostics}),
          events(std::make_shared<qvn::server::EventRoutes>(roles.event_bus, roles.diagnostics)),
          api(roles.guide, roles.lineup, roles.logos, qvn::delivery::ScanDesk(roles.scan_control, roles.scan_plans, roles.plans), roles.recordings, options.token,
              roles.signal, roles.device_views, roles.diagnostics, qvn::delivery::NativeApiFrontend::default_signal_pace, roles.log_failures,
              groups_of(roles, teletext, events)),
          hdhomerun(identity_of(roles, options), roles.lineup, roles.channels, roles.recordings, roles.scan_status, roles.diagnostics),
          satip(SatIpServiceMaker().make())
    {
    }

    /// @brief Ends the streams of events first, so that stopping the frontend waits for no request.
    ~State() { events->close(); }

    State(const State&) = delete;
    State& operator=(const State&) = delete;

    /// @brief Starts every frontend the options ask for, each in a step of its own, and stops at the first that fails.
    std::expected<void, Error> bring_up(const ServerOptions& options)
    {
        return start_native(options)
            .and_then([&] { return satip->start(roles, options); })
            .and_then([&] { return start_hdhomerun(options); })
            .and_then([&] { return start_discovery(options); });
    }

    std::expected<void, Error> start_native(const ServerOptions& options)
    {
        const auto bound = api.start(options.listen, options.api_port);
        if (!bound) { return FrontendRefusal().of(*roles.diagnostics, "native interface", bound.error()); }
        api_port = *bound;
        roles.diagnostics->info("server.native", "The native interface listens on port {}.", api_port);
        return {};
    }

    std::expected<void, Error> start_hdhomerun(const ServerOptions& options)
    {
        const auto bound = hdhomerun.start(options.listen, options.port);
        if (!bound) { return FrontendRefusal().of(*roles.diagnostics, "HDHomeRun", bound.error()); }
        port = *bound;
        roles.diagnostics->info("server.hdhomerun", "The HDHomeRun frontend listens on port {}.", port);
        return {};
    }

    std::expected<void, Error> start_discovery(const ServerOptions& options)
    {
        if (!options.discovery) { return {}; }
        discovery.emplace(qvn::delivery::HdHomeRunDiscovery(options.device_id, tuners.count()), port, roles.diagnostics);
        if (!discovery->start(options.discovery->address, qvn::delivery::HdHomeRunDiscovery::port)) {
            roles.diagnostics->warning("server.discovery", "Discovery is off: clients add the device by its address.");
        }
        return {};
    }

    SessionAccess::Hold held;
    const qvn::session::Roles& roles;
    AnnouncedTuners tuners;
    // Before the frontend, so it is destroyed after it.
    qvn::server::TeletextServices teletext;
    std::shared_ptr<qvn::server::EventRoutes> events;
    qvn::delivery::NativeApiFrontend api;
    qvn::delivery::HdHomeRunFrontend hdhomerun;
    std::unique_ptr<SatIpService> satip;
    std::optional<qvn::delivery::HdHomeRunDiscoveryResponder> discovery;
    std::uint16_t port = 0;
    std::uint16_t api_port = 0;
};

Server::Server(std::unique_ptr<State> state) noexcept : state_(std::move(state)) {}

Server::Server(Server&& other) noexcept = default;

Server& Server::operator=(Server&& other) noexcept = default;

Server::~Server()
{
    if (state_) { state_->roles.diagnostics->info("server.stopped", "The server is stopping."); }
}

std::expected<Server, Error> Server::start(Session& session, const ServerOptions& options)
{
    const auto held = SessionAccess().hold(session);
    if (!held) { return std::unexpected(Error::invalid_option); }
    auto& diagnostics = *held->roles->diagnostics;
    return qvn::session::FaultBoundary(diagnostics).refusing("server start", Error::listen_failed, [&]() -> std::expected<Server, Error> {
        const auto announced = StartRequirements().met(options, held->roles->backend.tuners(), diagnostics);
        if (!announced) { return std::unexpected(announced.error()); }
        auto state = std::make_unique<State>(*held, options, *announced);
        if (const auto up = state->bring_up(options); !up) { return std::unexpected(up.error()); }
        return Server(std::move(state));
    });
}

std::uint16_t Server::port() const
{
    QVN_EXPECTS(state_ != nullptr);
    return state_->port;
}

std::uint16_t Server::api_port() const
{
    QVN_EXPECTS(state_ != nullptr);
    return state_->api_port;
}

} // namespace qvntuner
