#pragma once

#include <memory>
#include <optional>
#include <string_view>

#include "application/diagnostics.hpp"

#include "application/guide_refresh.hpp"
#include "delivery/route_group.hpp"

namespace qvn::delivery {

/// @brief Serves the start, the status and the stop of a guide refresh.
class GuideRefreshRoutes final : public RouteGroup {
public:
    /// @brief Makes the routes.
    /// @param refresh The refresh asked; it outlives this object.
    /// @param diagnostics The port requests are written to.
    /// @pre The port is not null.
    GuideRefreshRoutes(application::GuideRefreshControl& refresh, std::shared_ptr<application::Diagnostics> diagnostics);

    /// @brief Mounts `POST`, `GET` and `DELETE` of `/api/v1/guide/refresh`.
    /// @param server The server of the native interface.
    /// @param token The secret the requests that start and stop a refresh carry.
    void mount(httplib::Server& server, const BearerToken& token) override;

    /// @inheritdoc
    [[nodiscard]] std::optional<std::string_view> log_route(const httplib::Request& request) const override;

private:
    /// @brief The refresh asked.
    application::GuideRefreshControl& refresh_;
    /// @brief Takes the lines of the routes.
    std::shared_ptr<application::Diagnostics> diagnostics_;
};

} // namespace qvn::delivery
