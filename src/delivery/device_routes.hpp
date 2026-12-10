#pragma once

#include <memory>
#include <optional>
#include <regex>
#include <string_view>

#include <spdlog/spdlog.h>

#include "application/device_capability_probe.hpp"
#include "delivery/diagnostic_channel.hpp"
#include "delivery/route_group.hpp"

namespace qvn::delivery {

/// @brief Serves what a tuner can do, one passport for each device the inventory lists.
class DeviceRoutes final : public RouteGroup {
public:
    /// @brief Makes the group.
    /// @param devices The inventory whose ordinals the routes use; it must outlive the group.
    /// @param probe Reads the passport of a device; it must outlive the group.
    /// @param logger The logger of the host.
    /// @exception std::invalid_argument The logger is null.
    DeviceRoutes(const application::DeviceInventory& devices, const application::DeviceCapabilityProbe& probe, std::shared_ptr<spdlog::logger> logger);

    /// @brief Mounts `GET /api/v1/devices/<n>/capabilities`, where `<n>` is the position of the device in `GET /api/v1/devices`.
    /// @param server The server of the native interface.
    void mount(httplib::Server& server, const BearerToken&) override;

    /// @inheritdoc
    [[nodiscard]] std::optional<std::string_view> log_route(const httplib::Request& request) const override;

private:
    void serve(const httplib::Request& request, httplib::Response& response) const;

    const application::DeviceInventory& devices_;
    const application::DeviceCapabilityProbe& probe_;
    std::shared_ptr<spdlog::logger> logger_;
    std::regex capabilities_;
    DiagnosticChannel diagnostic_;
};

} // namespace qvn::delivery
