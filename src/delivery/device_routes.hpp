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
    /// @brief Serves a request for a passport.
    /// @param request The request.
    /// @param response The answer.
    void serve(const httplib::Request& request, httplib::Response& response) const;

    /// @brief Finds the device at a position, writing the refusal when there is none.
    /// @param ordinal The position.
    /// @param response The answer, which receives the refusal.
    /// @return The device, or nothing.
    [[nodiscard]] std::optional<application::LocatedDevice> find_device(std::size_t ordinal, httplib::Response& response) const;

    /// @brief Probes a device and writes its passport, or the refusal.
    /// @param ordinal The position.
    /// @param device The device.
    /// @param response The answer.
    void answer_passport(std::size_t ordinal, const application::LocatedDevice& device, httplib::Response& response) const;

    /// @brief Takes the lines of the routes.
    std::shared_ptr<application::Diagnostics> diagnostics_;
    /// @brief The views made over an inventory, when the group was made over one.
    std::unique_ptr<application::InventoryViews> owned_views_;
    /// @brief The devices with their positions and states.
    const application::DeviceViews& views_;
    /// @brief Reads the passport of a device.
    const application::DeviceCapabilityProbe& probe_;
    /// @brief Matches the path of the route.
    std::regex capabilities_;
    /// @brief Limits the probes in progress.
    mutable SeatLimit probes_;
};

} // namespace qvn::delivery
