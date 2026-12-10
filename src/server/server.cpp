#include <expected>
#include <format>
#include <limits>
#include <memory>
#include <optional>
#include <string_view>
#include <utility>

#include <spdlog/spdlog.h>

#include "delivery/device_routes.hpp"
#include "delivery/hdhomerun_discovery_responder.hpp"
#include "delivery/hdhomerun_frontend.hpp"
#include "delivery/native_api_frontend.hpp"
#include "delivery/scan_desk.hpp"
#include "qvntuner/server.hpp"
#include "server/satip_service.hpp"
#include "session/fault_boundary.hpp"
#include "session/precondition.hpp"
#include "session/session_access.hpp"

namespace qvntuner {

namespace {

constexpr std::size_t shortest_token = 16;

/// @brief Makes the groups of routes the native interface serves beside its own.
qvn::delivery::NativeApiFrontend::RouteGroups groups_of(const qvn::session::Roles& roles)
{
    qvn::delivery::NativeApiFrontend::RouteGroups groups;
    if (roles.probe != nullptr) { groups.push_back(std::make_shared<qvn::delivery::DeviceRoutes>(roles.inventory, *roles.probe, roles.log)); }
    return groups;
}

qvn::delivery::DeviceIdentity identity_of(const qvn::session::Roles& roles, const ServerOptions& options)
{
    return {std::format("{:08X}", options.device_id), options.name, "", roles.backend.tuners()};
}

} // namespace

struct Server::State {
    State(SessionAccess::Hold session, const ServerOptions& options)
        : held(std::move(session)),
          roles(*held.roles),
          api(roles.guide, roles.lineup, qvn::delivery::ScanDesk(roles.scan_control, roles.scan_plans, roles.plans), roles.recordings, options.token,
              roles.signal, roles.inventory, roles.log, qvn::delivery::NativeApiFrontend::default_signal_pace, {}, groups_of(roles)),
          hdhomerun(identity_of(roles, options), roles.lineup, roles.channels, roles.recordings, roles.scan_status, roles.log),
          satip(SatIpServiceMaker().make())
    {
    }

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
        if (!bound) { return refuse("native interface", bound.error()); }
        api_port = *bound;
        return {};
    }

    std::expected<void, Error> start_hdhomerun(const ServerOptions& options)
    {
        const auto bound = hdhomerun.start(options.listen, options.port);
        if (!bound) { return refuse("HDHomeRun", bound.error()); }
        port = *bound;
        return {};
    }

    std::expected<void, Error> start_discovery(const ServerOptions& options)
    {
        if (!options.discovery) { return {}; }
        // `Server::start` refused a backend with more tuners than a discovery answer can name.
        const auto tuners = static_cast<std::uint8_t>(roles.backend.tuners());
        discovery.emplace(qvn::delivery::HdHomeRunDiscovery(options.device_id, tuners), port, roles.log);
        if (!discovery->start("0.0.0.0", qvn::delivery::HdHomeRunDiscovery::port)) {
            SPDLOG_LOGGER_WARN(roles.log, "Discovery is off: clients add the device by its address.");
        }
        return {};
    }

    std::unexpected<Error> refuse(std::string_view frontend, qvn::delivery::FrontendError error) const
    {
        SPDLOG_LOGGER_ERROR(roles.log, "The {} frontend could not be served: {}.", frontend, qvn::delivery::code_of(error));
        return std::unexpected(Error::listen_failed);
    }

    SessionAccess::Hold held;
    const qvn::session::Roles& roles;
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

Server::~Server() = default;

std::expected<Server, Error> Server::start(Session& session, const ServerOptions& options)
{
    const auto held = SessionAccess().hold(session);
    if (!held) { return std::unexpected(Error::invalid_option); }
    return qvn::session::FaultBoundary(held->roles->log).refusing("server start", Error::listen_failed, [&]() -> std::expected<Server, Error> {
        if (!options.token.empty() && options.token.size() < shortest_token) { return std::unexpected(Error::invalid_option); }
        if (options.port != 0 && options.port == options.api_port) { return std::unexpected(Error::invalid_option); }
        if (!std::in_range<std::uint8_t>(held->roles->backend.tuners())) {
            SPDLOG_LOGGER_ERROR(held->roles->log, "A discovery answer names at most 255 tuners.");
            return std::unexpected(Error::invalid_option);
        }
        auto state = std::make_unique<State>(*held, options);
        if (const auto up = state->bring_up(options); !up) { return std::unexpected(up.error()); }
        return Server(std::move(state));
    });
}

std::uint16_t Server::port() const noexcept
{
    QVN_EXPECTS(state_ != nullptr);
    return state_->port;
}

std::uint16_t Server::api_port() const noexcept
{
    QVN_EXPECTS(state_ != nullptr);
    return state_->api_port;
}

} // namespace qvntuner
