#pragma once

#include <chrono>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "application/band_plan_registry.hpp"
#include "application/diagnostics.hpp"
#include "delivery/route_group.hpp"

namespace qvn::delivery {

/// @brief Serves the plans a scan may ask.
class PlanRoutes final : public RouteGroup {
public:
    /// @brief Makes the routes.
    /// @param plans The plan table; it outlives this object.
    /// @param lock_wait The longest wait for a tuner to lock.
    /// @param diagnostics The port the requests are written to.
    /// @pre The port is not null.
    PlanRoutes(const application::BandPlanRegistry& plans, std::chrono::milliseconds lock_wait, std::shared_ptr<application::Diagnostics> diagnostics);

    /// @brief Mounts `GET /api/v1/scan/plans`.
    /// @param server The server of the native interface.
    /// @param token Not asked: the route only reads.
    void mount(httplib::Server& server, const BearerToken& token) override;

    /// @inheritdoc
    [[nodiscard]] std::optional<std::string_view> log_route(const httplib::Request& request) const override;

private:
    /// @brief The plan table.
    const application::BandPlanRegistry& plans_;
    /// @brief The longest wait for a tuner to lock.
    std::chrono::milliseconds lock_wait_;
    /// @brief Takes the lines of the routes.
    std::shared_ptr<application::Diagnostics> diagnostics_;
};

} // namespace qvn::delivery
