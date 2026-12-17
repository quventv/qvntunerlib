#pragma once

#include <memory>
#include <optional>
#include <string_view>

#include "application/diagnostics.hpp"
#include "application/tuner_usage.hpp"
#include "delivery/route_group.hpp"

namespace qvn::delivery {

/// @brief Serves what holds each tuner: `GET /api/v1/tuners`.
/// @details The document says which channel each tuner is on and how many viewers and leases hold it, so it asks for the token, as
/// the routes that change the device do.
class TunerRoutes final : public RouteGroup {
public:
    /// @brief Makes the group.
    /// @param usage What holds each tuner; it must outlive the group.
    /// @param diagnostics The port the refusals are written to; not null.
    TunerRoutes(const application::TunerUsageSource& usage, std::shared_ptr<application::Diagnostics> diagnostics);

    /// @brief Mounts `GET /api/v1/tuners`.
    /// @param server The server of the native interface.
    /// @param token The secret the route asks for; 401 `token.invalid` without it, 403 `tuners.disabled` when the host set none.
    void mount(httplib::Server& server, const BearerToken& token) override;

    /// @inheritdoc
    [[nodiscard]] std::optional<std::string_view> log_route(const httplib::Request& request) const override;

private:
    /// @brief Serves the usage of the tuners, after the token is checked.
    /// @param request The request.
    /// @param response The answer.
    /// @param token The secret the request has to carry.
    void serve(const httplib::Request& request, httplib::Response& response, const BearerToken& token) const;

    /// @brief What holds each tuner.
    const application::TunerUsageSource& usage_;
    /// @brief Takes the lines of the routes.
    std::shared_ptr<application::Diagnostics> diagnostics_;
};

} // namespace qvn::delivery
