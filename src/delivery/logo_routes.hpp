#pragma once

#include <cstddef>
#include <memory>
#include <optional>
#include <string_view>

#include <httplib.h>

#include "application/diagnostics.hpp"
#include "application/lineup_source.hpp"
#include "application/logo_archive.hpp"
#include "delivery/route_group.hpp"

namespace qvn::delivery {

/// @brief Serves, sets and removes the logo of a channel.
class LogoRoutes final : public RouteGroup {
public:
    /// @brief Makes the routes.
    /// @param lineup The line-up whose numbers the paths name; it outlives this object.
    /// @param logos The catalogue of the logos; it outlives this object.
    /// @param diagnostics The port requests are written to.
    /// @pre The port is not null.
    LogoRoutes(const application::LineupSource& lineup, application::LogoCatalogue& logos, std::shared_ptr<application::Diagnostics> diagnostics);

    /// @brief Mounts `GET`, `PUT` and `DELETE` of `/api/v1/channels/<number>/logo`.
    /// @param server The server of the native interface.
    /// @param token The secret that `PUT` and `DELETE` carry; `GET` reads only.
    void mount(httplib::Server& server, const BearerToken& token) override;

    /// @inheritdoc
    [[nodiscard]] std::optional<std::string_view> log_route(const httplib::Request& request) const override;

    /// @inheritdoc
    /// @details A `PUT` of the path of a logo carries an image, which may be as large as a logo.
    [[nodiscard]] std::optional<std::size_t> body_limit(const httplib::Request& request) const override;

    /// @inheritdoc
    void refuse_oversized(httplib::Response& response) const override;

private:
    [[nodiscard]] std::optional<domain::ServiceIdentity> service_of(const httplib::Request& request, httplib::Response& response) const;
    [[nodiscard]] bool permits(const httplib::Request& request, httplib::Response& response) const;
    void fail(httplib::Response& response, application::LogoError error) const;
    void serve(const httplib::Request& request, httplib::Response& response) const;
    void keep(const httplib::Request& request, httplib::Response& response) const;
    void drop(const httplib::Request& request, httplib::Response& response) const;

    const application::LineupSource& lineup_;
    application::LogoCatalogue& logos_;
    std::optional<TokenGate> gate_;
    std::shared_ptr<application::Diagnostics> diagnostics_;
};

} // namespace qvn::delivery