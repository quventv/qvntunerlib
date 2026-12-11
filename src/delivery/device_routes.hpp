#pragma once

#include <memory>
#include <optional>
#include <regex>
#include <string_view>

#include "application/device_capability_probe.hpp"
#include "application/device_views.hpp"
#include "application/diagnostics.hpp"
#include "delivery/route_group.hpp"
#include "delivery/seat_limit.hpp"

namespace qvn::delivery {

/// @brief Serves what a tuner can do, one passport for each device the inventory lists.
class DeviceRoutes final : public RouteGroup {
public:
    /// @brief Makes the group.
    /// @param devices The inventory whose ordinals the routes use; it must outlive the group.
    /// @param probe Reads the passport of a device; it must outlive the group.
    /// @param diagnostics The port the refusals and failures are written to.
    /// @param max_probes How many requests may list the devices and probe one at once; each holds a worker of the frontend.
    /// @pre The port is not null.
    DeviceRoutes(const application::DeviceInventory& devices, const application::DeviceCapabilityProbe& probe,
        std::shared_ptr<application::Diagnostics> diagnostics, std::size_t max_probes = 2);

    /// @brief Makes the group over views that keep their positions.
    /// @param views The devices with their positions and states; it must outlive the group.
    /// @param probe Reads the passport of a device; it must outlive the group.
    /// @param diagnostics The port the refusals and failures are written to.
    /// @param max_probes How many requests may list the devices and probe one at once.
    /// @pre The port is not null.
    DeviceRoutes(const application::DeviceViews& views, const application::DeviceCapabilityProbe& probe,
        std::shared_ptr<application::Diagnostics> diagnostics, std::size_t max_probes = 2);

    /// @brief Mounts `GET /api/v1/devices/<n>/capabilities`, where `<n>` is the position of the device in `GET /api/v1/devices`.
    /// @details The route reads only and asks for no token, so the probes in progress are limited: a request past the limit is refused
    /// with 503 `device.busy` and lists and probes nothing; a platform that reads no passport answers 501 `passport.unsupported`.
    /// @param server The server of the native interface.
    void mount(httplib::Server& server, const BearerToken&) override;

    /// @inheritdoc
    [[nodiscard]] std::optional<std::string_view> log_route(const httplib::Request& request) const override;

private:
    void serve(const httplib::Request& request, httplib::Response& response) const;
    [[nodiscard]] std::optional<application::LocatedDevice> find_device(std::size_t ordinal, httplib::Response& response) const;
    void answer_passport(std::size_t ordinal, const application::LocatedDevice& device, httplib::Response& response) const;

    std::shared_ptr<application::Diagnostics> diagnostics_;
    std::unique_ptr<application::InventoryViews> owned_views_;
    const application::DeviceViews& views_;
    const application::DeviceCapabilityProbe& probe_;
    std::regex capabilities_;
    mutable SeatLimit probes_;
};

} // namespace qvn::delivery
