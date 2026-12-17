#pragma once

#include <memory>
#include <optional>
#include <string_view>

#include "application/diagnostics.hpp"

#include "application/lineup_source.hpp"
#include "application/logo_archive.hpp"
#include "delivery/route_group.hpp"

namespace qvn::delivery {

/// @brief Serves what is known about one channel of the line-up.
class ServiceRoutes final : public RouteGroup {
public:
    /// @brief Makes the routes.
    /// @param lineup The line-up served; it outlives this object.
    /// @param logos Says which logo each channel has; it outlives this object.
    /// @param diagnostics The port refusals are written to.
    /// @pre The port is not null.
    ServiceRoutes(const application::LineupSource& lineup, const application::LogoCatalogue& logos, std::shared_ptr<application::Diagnostics> diagnostics);

    /// @brief Mounts `GET /api/v1/channels/<number>` and `GET /api/v1/channels?service=<onid>.<tsid>.<sid>`.
    /// @param server The server of the native interface.
    /// @param token Not asked: the route only reads.
    void mount(httplib::Server& server, const BearerToken& token) override;

    /// @inheritdoc
    [[nodiscard]] std::optional<std::string_view> log_route(const httplib::Request& request) const override;

private:
    /// @brief The line-up served.
    const application::LineupSource& lineup_;
    /// @brief Says which logo each channel has.
    const application::LogoCatalogue& logos_;
    /// @brief Takes the lines of the routes.
    std::shared_ptr<application::Diagnostics> diagnostics_;
};

} // namespace qvn::delivery
