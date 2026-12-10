#include <expected>
#include <format>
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
#if defined(QVN_HAS_SATIP_FRONTEND)
#include "delivery/satip_announcement.hpp"
#include "delivery/satip_description_frontend.hpp"
#include "delivery/satip_frontend.hpp"
#endif
#include "qvntuner/server.hpp"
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
    State(const qvn::session::Roles& held, const ServerOptions& options)
        : roles(held),
          api(roles.guide, roles.lineup, qvn::delivery::ScanDesk(roles.scan_control, roles.scan_plans, roles.plans), roles.recordings, options.token,
              roles.signal, roles.inventory, roles.log, qvn::delivery::NativeApiFrontend::default_signal_pace, {}, groups_of(roles)),
          hdhomerun(identity_of(roles, options), roles.lineup, roles.channels, roles.recordings, roles.scan_status, roles.log)
#if defined(QVN_HAS_SATIP_FRONTEND)
          ,
          satip(roles.multiplexes, roles.signal, roles.log)
#endif
    {
    }

    /// @brief Starts every frontend the options ask for.
    /// @return Nothing, or `Error::listen_failed` for the first frontend that could not listen.
    std::expected<void, Error> bring_up(const ServerOptions& options)
    {
        const auto fail = [this](std::string_view name, auto error) {
            SPDLOG_LOGGER_ERROR(roles.log, "The {} frontend could not be served: {}.", name, qvn::delivery::code_of(error));
            return std::unexpected(Error::listen_failed);
        };
        const auto api_bound = api.start(options.listen, options.api_port);
        if (!api_bound) { return fail("native interface", api_bound.error()); }
        api_port = *api_bound;
#if defined(QVN_HAS_SATIP_FRONTEND)
        if (options.satip) {
            const auto rtsp_port = satip.start(options.listen, options.satip_port);
            if (!rtsp_port) { return fail("SAT>IP", rtsp_port.error()); }
            description = qvn::delivery::SatIpDeviceDescription::make(options.device_id, options.name, *rtsp_port, roles.carrier_plan, roles.backend.tuners());
            if (!description) {
                SPDLOG_LOGGER_ERROR(roles.log, "The SAT>IP frontend has no supported carrier plan.");
                return std::unexpected(Error::invalid_option);
            }
            description_frontend = std::make_unique<qvn::delivery::SatIpDescriptionFrontend>(*description, roles.log);
            const auto description_port = description_frontend->start(options.listen, options.satip_description_port);
            if (!description_port) { return fail("SAT>IP description", description_port.error()); }
            description_port = *description_port;
        }
#else
        if (options.satip) {
            SPDLOG_LOGGER_ERROR(roles.log, "This build does not contain the SAT>IP frontend.");
            return std::unexpected(Error::invalid_option);
        }
#endif
        const auto bound = hdhomerun.start(options.listen, options.port);
        if (!bound) { return fail("HDHomeRun", bound.error()); }
        port = *bound;
        if (options.discovery) {
            discovery.emplace(qvn::delivery::HdHomeRunDiscovery(options.device_id, static_cast<std::uint8_t>(roles.backend.tuners())), port, roles.log);
            if (!discovery->start("0.0.0.0", qvn::delivery::HdHomeRunDiscovery::port)) {
                SPDLOG_LOGGER_WARN(roles.log, "Discovery is off: clients add the device by its address.");
            }
#if defined(QVN_HAS_SATIP_FRONTEND)
            if (description && description_port) {
                announcement.emplace(*description, options.listen, *description_port);
                if (!announcement->started()) { SPDLOG_LOGGER_WARN(roles.log, "SAT>IP discovery is off: clients add the device by its address."); }
            }
#endif
        }
        return {};
    }

    const qvn::session::Roles& roles;
    qvn::delivery::NativeApiFrontend api;
    qvn::delivery::HdHomeRunFrontend hdhomerun;
#if defined(QVN_HAS_SATIP_FRONTEND)
    qvn::delivery::SatIpFrontend satip;
    std::optional<qvn::delivery::SatIpDeviceDescription> description;
    std::unique_ptr<qvn::delivery::SatIpDescriptionFrontend> description_frontend;
    std::optional<std::uint16_t> description_port;
    std::optional<qvn::delivery::SatIpAnnouncement> announcement;
#endif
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
    const auto* roles = SessionAccess().roles_of(session);
    if (roles == nullptr) { return std::unexpected(Error::invalid_option); }
    if (!options.token.empty() && options.token.size() < shortest_token) { return std::unexpected(Error::invalid_option); }
    if (options.port != 0 && options.port == options.api_port) { return std::unexpected(Error::invalid_option); }
    auto state = std::make_unique<State>(*roles, options);
    if (const auto up = state->bring_up(options); !up) { return std::unexpected(up.error()); }
    return Server(std::move(state));
}

std::uint16_t Server::port() const noexcept
{
    return state_->port;
}

std::uint16_t Server::api_port() const noexcept
{
    return state_->api_port;
}

} // namespace qvntuner
