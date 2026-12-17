#pragma once

#include <memory>
#include <optional>
#include <string_view>

#include "application/diagnostics.hpp"
#include "application/signal_probe.hpp"
#include "delivery/route_group.hpp"

namespace qvn::delivery {

/// @brief Serves the signal probe: `POST` and `DELETE /api/v1/signal/probe`.
class ProbeRoutes final : public RouteGroup {
public:
    /// @brief Makes the group.
    /// @param probe Starts and stops the probe; it must outlive the group.
    /// @param diagnostics The port the refusals are written to; not null.
    ProbeRoutes(application::ProbeControl& probe, std::shared_ptr<application::Diagnostics> diagnostics);

    /// @brief Mounts the two routes, which ask for the token: 401 `token.invalid` without it, 403 `probe.disabled` when the host set none.
    /// @details `POST` takes `{"carrier":"<text>"}` in the grammar of `--carrier` and answers 202 `{"tuner":<index>}`; a body that is not
    /// that is 400 `probe.invalid`, a carrier outside the grammar 400 `scan.invalid_carrier`, no tuner to take 409 `tuner.busy`, a thread
    /// the system refused 503 `tuner.failed`. `DELETE` answers 204, also when no probe runs.
    /// @param server The server of the native interface.
    /// @param token The secret the routes ask for.
    void mount(httplib::Server& server, const BearerToken& token) override;

    /// @inheritdoc
    [[nodiscard]] std::optional<std::string_view> log_route(const httplib::Request& request) const override;

private:
    /// @brief Serves `POST`.
    /// @param request The request.
    /// @param response The answer.
    /// @param token The secret the request carries.
    void start(const httplib::Request& request, httplib::Response& response, const BearerToken& token) const;

    /// @brief Serves `DELETE`.
    /// @param request The request.
    /// @param response The answer.
    /// @param token The secret the request carries.
    void stop(const httplib::Request& request, httplib::Response& response, const BearerToken& token) const;

    /// @brief Starts and stops the probe.
    application::ProbeControl& probe_;
    /// @brief Takes the lines of the routes.
    std::shared_ptr<application::Diagnostics> diagnostics_;
};

} // namespace qvn::delivery
