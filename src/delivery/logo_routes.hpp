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
    /// @brief Finds the service a path names, writing the refusal when it names none.
    /// @param request The request.
    /// @param response The answer, which receives the refusal.
    /// @return The identity, or nothing.
    [[nodiscard]] std::optional<domain::ServiceIdentity> service_of(const httplib::Request& request, httplib::Response& response) const;

    /// @brief Checks the token of a request that changes a logo.
    /// @param request The request.
    /// @param response The answer, which receives the refusal.
    /// @return True when the request may go on.
    [[nodiscard]] bool permits(const httplib::Request& request, httplib::Response& response) const;

    /// @brief Writes the refusal of the catalogue.
    /// @param response The answer.
    /// @param error The refusal.
    void fail(httplib::Response& response, application::LogoError error) const;

    /// @brief Serves `GET`.
    /// @param request The request.
    /// @param response The answer.
    void serve(const httplib::Request& request, httplib::Response& response) const;

    /// @brief Serves `PUT`.
    /// @param request The request.
    /// @param response The answer.
    void keep(const httplib::Request& request, httplib::Response& response) const;

    /// @brief Serves `DELETE`.
    /// @param request The request.
    /// @param response The answer.
    void drop(const httplib::Request& request, httplib::Response& response) const;

    /// @brief The line-up whose numbers the paths name.
    const application::LineupSource& lineup_;
    /// @brief The catalogue of the logos.
    application::LogoCatalogue& logos_;
    /// @brief Checks the token; made when the routes are mounted.
    std::optional<TokenGate> gate_;
    /// @brief Takes the lines of the routes.
    std::shared_ptr<application::Diagnostics> diagnostics_;
};

} // namespace qvn::delivery