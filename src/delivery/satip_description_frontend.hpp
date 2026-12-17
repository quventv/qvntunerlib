#pragma once

#include "delivery/delivery_frontend.hpp"
#include "delivery/satip_announcement.hpp"

namespace qvn::delivery {

/// @brief Serves the UPnP description of a SAT>IP server, separate from its RTSP transport.
class SatIpDescriptionFrontend final : public HttpDeliveryFrontend {
public:
    /// @brief Makes the description endpoint.
    /// @param device The description of the server.
    /// @param diagnostics The port of the host.
    SatIpDescriptionFrontend(const SatIpDeviceDescription& device, std::shared_ptr<application::Diagnostics> diagnostics)
        : HttpDeliveryFrontend(std::move(diagnostics)), document_(device.xml()) {}

    /// @brief Stops the server before the document goes.
    ~SatIpDescriptionFrontend() override { stop(); }

protected:
    /// @inheritdoc
    [[nodiscard]] std::string_view name() const override { return "SAT>IP description"; }

    /// @inheritdoc
    void mount(httplib::Server& server) override;

    /// @inheritdoc
    [[nodiscard]] std::string_view log_route(const httplib::Request& request) const override;

private:
    /// @brief The description, written once.
    std::string document_;
};

} // namespace qvn::delivery
