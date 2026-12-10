#include "delivery/guide_refresh_routes.hpp"

#include <format>
#include <stdexcept>
#include <utility>

#include "delivery/guide_documents.hpp"

namespace qvn::delivery {

namespace {

constexpr const char* json = "application/json";

std::string refused(std::string_view code)
{
    return std::format(R"({{"code":"{}"}})", code);
}

} // namespace

GuideRefreshRoutes::GuideRefreshRoutes(application::GuideRefreshControl& refresh, std::shared_ptr<spdlog::logger> logger)
    : refresh_(refresh), logger_(std::move(logger))
{
    if (!logger_) { throw std::invalid_argument("guide refresh routes logger"); }
}

void GuideRefreshRoutes::mount(httplib::Server& server, const BearerToken& token)
{
    // A request that changes the device names no refresh until it carries the secret.
    const auto permits = [this, &token](const httplib::Request& request, httplib::Response& response) {
        response.set_header("Cache-Control", "no-store");
        if (token.carried_by(request)) { return true; }
        SPDLOG_LOGGER_WARN(logger_, "A guide refresh request without the token was refused.");
        response.status = !token.configured() ? httplib::StatusCode::Forbidden_403 : httplib::StatusCode::Unauthorized_401;
        response.set_content(refused(!token.configured() ? "guide.refresh_disabled" : "token.invalid"), json);
        return false;
    };
    server.Get("/api/v1/guide/refresh", [this](const httplib::Request&, httplib::Response& response) {
        response.set_header("Cache-Control", "no-store");
        response.set_content(GuideDocuments().refresh(refresh_.status()), json);
    });
    server.Post("/api/v1/guide/refresh", [this, permits](const httplib::Request& request, httplib::Response& response) {
        if (!permits(request, response)) { return; }
        if (const auto started = refresh_.start(); !started) {
            SPDLOG_LOGGER_INFO(logger_, "A guide refresh was not started: {}.", application::code_of(started.error()));
            response.status = started.error() == application::GuideRefreshStartError::worker_unavailable ? httplib::StatusCode::ServiceUnavailable_503
                                                                                                          : httplib::StatusCode::Conflict_409;
            response.set_content(refused(application::code_of(started.error())), json);
            return;
        }
        SPDLOG_LOGGER_INFO(logger_, "A guide refresh was started.");
        response.status = httplib::StatusCode::Accepted_202;
        response.set_content(GuideDocuments().refresh(refresh_.status()), json);
    });
    server.Delete("/api/v1/guide/refresh", [this, permits](const httplib::Request& request, httplib::Response& response) {
        if (!permits(request, response)) { return; }
        refresh_.request_stop();
        SPDLOG_LOGGER_DEBUG(logger_, "A guide refresh stop was requested.");
        response.status = httplib::StatusCode::NoContent_204;
    });
}

std::optional<std::string_view> GuideRefreshRoutes::log_route(const httplib::Request& request) const
{
    if (request.path == "/api/v1/guide/refresh") { return "/api/v1/guide/refresh"; }
    return std::nullopt;
}

} // namespace qvn::delivery
