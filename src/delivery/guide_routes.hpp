#pragma once

#include <chrono>
#include <memory>
#include <optional>
#include <string_view>

#include "application/diagnostics.hpp"

#include "application/guide_store.hpp"
#include "application/lineup_source.hpp"
#include "application/network_clock.hpp"
#include "application/wall_clock.hpp"
#include "delivery/route_group.hpp"

namespace qvn::delivery {

/// @brief Serves what the guide holds for the channels of the line-up.
class GuideRoutes final : public RouteGroup {
public:
    /// @brief Makes the routes.
    /// @param lineup The line-up served; it outlives this object.
    /// @param events The events of the guide; they outlive this object.
    /// @param network The comparison of the local clock with the broadcast time; it outlives this object.
    /// @param clock Answers the present instant, in universal time; it outlives this object.
    /// @param diagnostics The port refusals are written to.
    /// @pre The port is not null.
    GuideRoutes(const application::LineupSource& lineup, const application::GuideEventSource& events, const application::NetworkClock& network,
        const application::WallClock& clock, std::shared_ptr<application::Diagnostics> diagnostics);

    /// @brief Mounts `GET /api/v1/guide/now`, `GET /api/v1/guide/clock` and `GET /api/v1/guide?channel=<n>&from=<unix>&to=<unix>`.
    /// @param server The server of the native interface.
    /// @param token Not asked: the route only reads.
    void mount(httplib::Server& server, const BearerToken& token) override;

    /// @inheritdoc
    [[nodiscard]] std::optional<std::string_view> log_route(const httplib::Request& request) const override;

private:
    /// @brief Serves `GET /api/v1/guide?channel=<n>&from=<unix>&to=<unix>`.
    /// @param request The request.
    /// @param response The answer.
    void serve_window(const httplib::Request& request, httplib::Response& response) const;

    const application::LineupSource& lineup_;
    const application::GuideEventSource& events_;
    const application::NetworkClock& network_;
    const application::WallClock& clock_;
    std::shared_ptr<application::Diagnostics> diagnostics_;
};

} // namespace qvn::delivery
