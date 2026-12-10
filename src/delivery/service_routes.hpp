#pragma once

#include <memory>
#include <optional>
#include <string_view>

#include <spdlog/spdlog.h>

#include "application/lineup_source.hpp"
#include "delivery/route_group.hpp"

namespace qvn::delivery {

/// @brief Serves what is known about one channel of the line-up.
class ServiceRoutes final : public RouteGroup {
public:
    /// @brief Makes the routes.
    /// @param lineup The line-up served; it outlives this object.
    /// @param logger The logger refusals are written to.
    /// @exception std::invalid_argument The logger is null.
    ServiceRoutes(const application::LineupSource& lineup, std::shared_ptr<spdlog::logger> logger);

    /// @brief Mounts `GET /api/v1/channels/<number>`.
    /// @param server The server of the native interface.
    /// @param token Not asked: the route only reads.
    void mount(httplib::Server& server, const BearerToken& token) override;

    /// @inheritdoc
    [[nodiscard]] std::optional<std::string_view> log_route(const httplib::Request& request) const override;

private:
    const application::LineupSource& lineup_;
    std::shared_ptr<spdlog::logger> logger_;
};

} // namespace qvn::delivery
