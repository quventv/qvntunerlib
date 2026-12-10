#include <memory>
#include <optional>

#include <spdlog/spdlog.h>

#include "delivery/satip_announcement.hpp"
#include "delivery/satip_description_frontend.hpp"
#include "delivery/satip_frontend.hpp"
#include "server/satip_service.hpp"

namespace qvntuner {

namespace {

/// @brief Serves SAT>IP over LIVE555: the RTSP frontend, the description of the device and its announcement.
class LiveSatIpService final : public SatIpService {
public:
    std::expected<void, Error> start(const qvn::session::Roles& roles, const ServerOptions& options) override
    {
        if (!options.satip.has_value()) { return {}; }
        frontend_ = std::make_unique<qvn::delivery::SatIpFrontend>(roles.multiplexes, roles.signal, roles.log);
        const auto rtsp_port = frontend_->start(options.listen, options.satip->rtsp_port);
        if (!rtsp_port) { return refuse(roles, "SAT>IP", rtsp_port.error()); }
        description_ = qvn::delivery::SatIpDeviceDescription::make(options.device_id, options.name, *rtsp_port, roles.carrier_plan, roles.backend.tuners());
        if (!description_) {
            SPDLOG_LOGGER_ERROR(roles.log, "The SAT>IP frontend has no supported carrier plan.");
            return std::unexpected(Error::invalid_option);
        }
        description_frontend_ = std::make_unique<qvn::delivery::SatIpDescriptionFrontend>(*description_, roles.log);
        const auto http_port = description_frontend_->start(options.listen, options.satip->description_port);
        if (!http_port) { return refuse(roles, "SAT>IP description", http_port.error()); }
        if (options.discovery) { announce(roles, options, *http_port); }
        return {};
    }

private:
    void announce(const qvn::session::Roles& roles, const ServerOptions& options, std::uint16_t http_port)
    {
        announcement_.emplace(*description_, options.listen, http_port);
        if (!announcement_->started()) { SPDLOG_LOGGER_WARN(roles.log, "SAT>IP discovery is off: clients add the device by its address."); }
    }

    static std::unexpected<Error> refuse(const qvn::session::Roles& roles, std::string_view name, qvn::delivery::FrontendError error)
    {
        SPDLOG_LOGGER_ERROR(roles.log, "The {} frontend could not be served: {}.", name, qvn::delivery::code_of(error));
        return std::unexpected(Error::listen_failed);
    }

    std::unique_ptr<qvn::delivery::SatIpFrontend> frontend_;
    std::optional<qvn::delivery::SatIpDeviceDescription> description_;
    std::unique_ptr<qvn::delivery::SatIpDescriptionFrontend> description_frontend_;
    std::optional<qvn::delivery::SatIpAnnouncement> announcement_;
};

} // namespace

std::unique_ptr<SatIpService> SatIpServiceMaker::make() const
{
    return std::make_unique<LiveSatIpService>();
}

} // namespace qvntuner
