#include <cstdint>
#include <expected>
#include <memory>
#include <optional>

#include "application/listener_lifecycle.hpp"
#include "delivery/satip_announcement.hpp"
#include "delivery/satip_description_frontend.hpp"
#include "server/frontend_refusal.hpp"
#include "server/satip_service.hpp"

namespace qvntuner {

namespace {

/// @brief Serves SAT>IP over LIVE555: the RTSP frontend, the description of the device and its announcement.
class LiveSatIpService final : public SatIpService {
public:
    /// @inheritdoc
    std::expected<void, Error> start(const qvn::session::Roles& roles, const ServerOptions& options) override
    {
        if (!options.satip.has_value()) { return {}; }
        if (roles.satip_frontends == nullptr) {
            roles.diagnostics->error("server.satip", "The session was opened without the SAT>IP frontend.");
            return std::unexpected(Error::invalid_option);
        }
        frontend_ = roles.satip_frontends->make(roles.multiplexes, roles.signal, roles.diagnostics, {});
        const auto rtsp_port = frontend_->start(options.listen, options.satip->rtsp_port);
        if (!rtsp_port) { return FrontendRefusal().of(*roles.diagnostics, "SAT>IP", rtsp_port.error()); }
        description_ = qvn::delivery::SatIpDeviceDescription::make(options.device_id, options.name, *rtsp_port, roles.carrier_plan, roles.backend.tuners());
        if (!description_) {
            roles.diagnostics->error("server.satip", "The SAT>IP frontend has no supported carrier plan.");
            return std::unexpected(Error::invalid_option);
        }
        description_frontend_ = std::make_unique<qvn::delivery::SatIpDescriptionFrontend>(*description_, roles.diagnostics);
        const auto http_port = description_frontend_->start(options.listen, options.satip->description_port);
        if (!http_port) { return FrontendRefusal().of(*roles.diagnostics, "SAT>IP description", http_port.error()); }
        if (options.discovery.has_value()) { announce(roles, options, *description_, *http_port); }
        return {};
    }

private:
    /// @brief Announces the device on the network.
    /// @param roles The roles of the session.
    /// @param options The options of the server.
    /// @param description The description of the device.
    /// @param http_port The port of the description.
    void announce(const qvn::session::Roles& roles, const ServerOptions& options, const qvn::delivery::SatIpDeviceDescription& description,
        std::uint16_t http_port)
    {
        announcement_.emplace(description, options.listen, http_port, roles.diagnostics);
        if (!announcement_->started()) { roles.diagnostics->warning("server.satip", "SAT>IP discovery is off: clients add the device by its address."); }
    }

    /// @brief The RTSP frontend.
    std::unique_ptr<qvn::application::ListenerLifecycle> frontend_;
    /// @brief The description of the device.
    std::optional<qvn::delivery::SatIpDeviceDescription> description_;
    /// @brief Serves the description.
    std::unique_ptr<qvn::delivery::SatIpDescriptionFrontend> description_frontend_;
    /// @brief The announcement of the device on the network.
    std::optional<qvn::delivery::SatIpAnnouncement> announcement_;
};

} // namespace

std::unique_ptr<SatIpService> SatIpServiceMaker::make() const
{
    return std::make_unique<LiveSatIpService>();
}

} // namespace qvntuner
