#pragma once

#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <string_view>

#include <spdlog/spdlog.h>

#include "application/guide_store.hpp"
#include "application/lineup_source.hpp"
#include "application/network_clock.hpp"
#include "delivery/route_group.hpp"

namespace qvn::delivery {

/// @brief Serves what the guide holds for the channels of the line-up.
class GuideRoutes final : public RouteGroup {
public:
    /// @brief Makes the routes.
    /// @param lineup The line-up served; it outlives this object.
    /// @param events The events of the guide; they outlive this object.
    /// @param network The comparison of the local clock with the broadcast time; it outlives this object.
    /// @param clock Answers the present instant, in universal time.
    /// @param logger The logger refusals are written to.
    /// @exception std::invalid_argument The clock or the logger is empty.
    GuideRoutes(const application::LineupSource& lineup, const application::GuideEventSource& events, const application::NetworkClock& network,
        std::function<std::chrono::sys_seconds()> clock, std::shared_ptr<spdlog::logger> logger);

    /// @brief Mounts `GET /api/v1/guide/now` and `GET /api/v1/guide/clock`.
    /// @param server The server of the native interface.
    /// @param token Not asked: the route only reads.
    void mount(httplib::Server& server, const BearerToken& token) override;

    /// @inheritdoc
    [[nodiscard]] std::optional<std::string_view> log_route(const httplib::Request& request) const override;

private:
    const application::LineupSource& lineup_;
    const application::GuideEventSource& events_;
    const application::NetworkClock& network_;
    std::function<std::chrono::sys_seconds()> clock_;
    std::shared_ptr<spdlog::logger> logger_;
};

} // namespace qvn::delivery
