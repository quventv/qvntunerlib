#include "delivery/guide_refresh_routes.hpp"

#include <stdexcept>
#include <string>
#include <utility>

#include "delivery/guide_documents.hpp"
#include "delivery/json_reply.hpp"

namespace qvn::delivery {

namespace {

/// @brief The path of the guide refresh, for the three verbs.
constexpr std::string_view refresh_path = "/api/v1/guide/refresh";

/// @brief Gets the status a refused start answers with.
/// @param error Why the start was refused.
/// @return A conflict for a refresh that cannot start now, and unavailable for a worker that could not be made.
[[nodiscard]] int status_of(application::GuideRefreshStartError error) noexcept
{
    switch (error) {
    case application::GuideRefreshStartError::already_running: return httplib::StatusCode::Conflict_409;
    case application::GuideRefreshStartError::empty_lineup: return httplib::StatusCode::Conflict_409;
    case application::GuideRefreshStartError::worker_unavailable: return httplib::StatusCode::ServiceUnavailable_503;
    }
    std::unreachable();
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
    const auto permits = [this, gate = TokenGate(token)](const httplib::Request& request, httplib::Response& response) {
        JsonReply(response).uncached();
        if (gate.admits(request, response, "guide.refresh_disabled")) { return true; }
        SPDLOG_LOGGER_WARN(logger_, "A guide refresh request without the token was refused.");
        return false;
    };
    server.Get(std::string(refresh_path), [this](const httplib::Request&, httplib::Response& response) {
        const JsonReply reply(response);
        reply.uncached();
        reply.document(GuideDocuments().refresh(refresh_.status()));
    });
    server.Post(std::string(refresh_path), [this, permits](const httplib::Request& request, httplib::Response& response) {
        if (!permits(request, response)) { return; }
        const JsonReply reply(response);
        if (const auto started = refresh_.start(); !started) {
            SPDLOG_LOGGER_INFO(logger_, "A guide refresh was not started: {}.", application::code_of(started.error()));
            reply.refuse(status_of(started.error()), application::code_of(started.error()));
            return;
        }
        SPDLOG_LOGGER_INFO(logger_, "A guide refresh was started.");
        response.status = httplib::StatusCode::Accepted_202;
        reply.document(GuideDocuments().refresh(refresh_.status()));
    });
    server.Delete(std::string(refresh_path), [this, permits](const httplib::Request& request, httplib::Response& response) {
        if (!permits(request, response)) { return; }
        refresh_.request_stop();
        SPDLOG_LOGGER_DEBUG(logger_, "A guide refresh stop was requested.");
        response.status = httplib::StatusCode::NoContent_204;
    });
}

std::optional<std::string_view> GuideRefreshRoutes::log_route(const httplib::Request& request) const
{
    if (request.path == refresh_path) { return refresh_path; }
    return std::nullopt;
}

} // namespace qvn::delivery
