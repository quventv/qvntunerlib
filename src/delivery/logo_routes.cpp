#include "delivery/logo_routes.hpp"

#include <algorithm>
#include <cstddef>
#include <format>
#include <optional>
#include <span>
#include <string_view>
#include <string>
#include <utility>

#include "application/channel_number.hpp"
#include "delivery/channel_lookup.hpp"
#include "delivery/delivery_frontend.hpp"
#include "delivery/json_reply.hpp"
#include "domain/contract.hpp"

namespace qvn::delivery {

static_assert(application::LogoKinds::most_bytes < HttpDeliveryFrontend::largest_request, "a logo must fit the largest request");

namespace {

/// @brief What a logo path starts with.
constexpr std::string_view path_prefix = "/api/v1/channels/";
/// @brief What a logo path ends with.
constexpr std::string_view path_suffix = "/logo";
/// @brief The name of the route in the log, which never carries the number.
constexpr std::string_view logo_route = "/api/v1/channels/<number>/logo";

/// @brief Gets the number a logo path names.
/// @param path The path of a request.
/// @return The text between the channels prefix and the logo suffix, one segment and not empty; nothing for any other path.
[[nodiscard]] std::optional<std::string_view> number_in(std::string_view path) noexcept
{
    if (!path.starts_with(path_prefix) || !path.ends_with(path_suffix) || path.size() <= path_prefix.size() + path_suffix.size()) { return std::nullopt; }
    const auto middle = path.substr(path_prefix.size(), path.size() - path_prefix.size() - path_suffix.size());
    if (middle.find('/') != std::string_view::npos) { return std::nullopt; }
    return middle;
}

/// @brief Gets the status the refusal of the catalogue answers with.
/// @param error The refusal.
/// @return The status.
[[nodiscard]] int status_of(application::LogoError error) noexcept
{
    switch (error) {
    case application::LogoError::absent: return httplib::StatusCode::NotFound_404;
    case application::LogoError::too_large: return httplib::StatusCode::PayloadTooLarge_413;
    case application::LogoError::unsupported: return httplib::StatusCode::UnsupportedMediaType_415;
    case application::LogoError::store_full: return httplib::StatusCode::Conflict_409;
    case application::LogoError::storage: return httplib::StatusCode::InternalServerError_500;
    }
    std::unreachable();
}

/// @brief Writes the entity tag a version stands for.
/// @param version The version.
/// @return The quoted tag.
[[nodiscard]] std::string etag_of(std::string_view version) { return std::format("\"{}\"", version); }

/// @brief Tells whether `If-None-Match` names a tag, weak comparison as RFC 9110 asks for a conditional GET.
/// @param header The value of the header.
/// @param etag The quoted tag of the image.
/// @return `true` for `*`, or for a list that holds the tag with or without the weak prefix.
[[nodiscard]] bool names(std::string_view header, std::string_view etag)
{
    while (!header.empty()) {
        const auto comma = header.find(',');
        auto item = header.substr(0, comma);
        header = comma == std::string_view::npos ? std::string_view{} : header.substr(comma + 1);
        const auto first = item.find_first_not_of(" \t");
        if (first == std::string_view::npos) { continue; }
        item = item.substr(first, item.find_last_not_of(" \t") - first + 1);
        if (item == "*") { return true; }
        if (item.starts_with("W/")) { item.remove_prefix(2); }
        if (item == etag) { return true; }
    }
    return false;
}

} // namespace

LogoRoutes::LogoRoutes(const application::LineupSource& lineup, application::LogoCatalogue& logos, std::shared_ptr<application::Diagnostics> diagnostics)
    : lineup_(lineup), logos_(logos), diagnostics_(std::move(diagnostics))
{
    QVN_EXPECTS(diagnostics_ != nullptr);
}

std::optional<std::size_t> LogoRoutes::body_limit(const httplib::Request& request) const
{
    if (request.method != "PUT" || !number_in(request.path).has_value()) { return std::nullopt; }
    return application::LogoKinds::most_bytes;
}

void LogoRoutes::refuse_oversized(httplib::Response& response) const
{
    JsonReply(response).refuse(httplib::StatusCode::PayloadTooLarge_413, "logo.too_large");
}

void LogoRoutes::mount(httplib::Server& server, const BearerToken& token)
{
    gate_.emplace(token);
    const auto pattern = std::format("{}([^/]+){}", path_prefix, path_suffix);
    server.Get(pattern, [this](const httplib::Request& request, httplib::Response& response) { serve(request, response); });
    server.Put(pattern, [this](const httplib::Request& request, httplib::Response& response) { keep(request, response); });
    server.Delete(pattern, [this](const httplib::Request& request, httplib::Response& response) { drop(request, response); });
}

std::optional<domain::ServiceIdentity> LogoRoutes::service_of(const httplib::Request& request, httplib::Response& response) const
{
    const auto number = application::ChannelNumber::from_text(request.matches[1].str());
    if (!number) {
        diagnostics_->debug("logo.channel_invalid", "A logo request named no valid number.");
        JsonReply(response).refuse(httplib::StatusCode::BadRequest_400, "channel.invalid");
        return std::nullopt;
    }
    const auto listed = ChannelLookup(lineup_).by_number(number->value());
    if (!listed) {
        diagnostics_->debug("logo.channel_unknown", "A logo request named a number the line-up does not hold.");
        JsonReply(response).refuse(httplib::StatusCode::NotFound_404, "channel.unknown");
        return std::nullopt;
    }
    return listed->service.identity();
}

bool LogoRoutes::permits(const httplib::Request& request, httplib::Response& response) const
{
    if (gate_->admits(request, response, "logo.disabled")) { return true; }
    diagnostics_->warning("logo.unauthorized", "A logo request without the token was refused.");
    return false;
}

void LogoRoutes::fail(httplib::Response& response, application::LogoError error) const
{
    if (error == application::LogoError::storage) {
        diagnostics_->warning("logo.storage_failed", "A logo could not be read or written.");
        JsonReply(response).refuse(httplib::StatusCode::InternalServerError_500, "tuner.failed");
        return;
    }
    JsonReply(response).refuse(status_of(error), application::code_of(error));
}

void LogoRoutes::serve(const httplib::Request& request, httplib::Response& response) const
{
    const auto service = service_of(request, response);
    if (!service) { return; }
    const auto held = logos_.get(*service);
    if (!held) {
        fail(response, held.error());
        return;
    }
    const auto etag = etag_of(held->info.version);
    response.set_header("ETag", etag);
    // One address serves every version, so caches revalidate.
    response.set_header("Cache-Control", "no-cache");
    response.set_header("X-Content-Type-Options", "nosniff");
    if (names(request.get_header_value("If-None-Match"), etag)) {
        response.status = httplib::StatusCode::NotModified_304;
        return;
    }
    response.set_content(reinterpret_cast<const char*>(held->bytes.data()), held->bytes.size(), std::string(application::LogoKinds::media_type_of(held->info.kind)));
}

void LogoRoutes::keep(const httplib::Request& request, httplib::Response& response) const
{
    if (!permits(request, response)) { return; }
    const auto service = service_of(request, response);
    if (!service) { return; }
    const auto stored = logos_.set(*service, std::as_bytes(std::span(request.body)));
    if (!stored) {
        diagnostics_->debug("logo.refused", "A logo was refused: {}.", application::code_of(stored.error()));
        fail(response, stored.error());
        return;
    }
    diagnostics_->debug("logo.stored", "A logo of {} bytes was stored.", stored->size);
    JsonReply(response).uncached();
    JsonReply(response).document(std::format(R"({{"version":"{}","contentType":"{}","size":{}}})", stored->version,
        application::LogoKinds::media_type_of(stored->kind), stored->size));
}

void LogoRoutes::drop(const httplib::Request& request, httplib::Response& response) const
{
    if (!permits(request, response)) { return; }
    const auto service = service_of(request, response);
    if (!service) { return; }
    if (const auto removed = logos_.remove(*service); !removed) {
        fail(response, removed.error());
        return;
    }
    diagnostics_->debug("logo.removed", "A logo was removed.");
    JsonReply(response).uncached();
    response.status = httplib::StatusCode::NoContent_204;
}

std::optional<std::string_view> LogoRoutes::log_route(const httplib::Request& request) const
{
    if (number_in(request.path)) { return logo_route; }
    return std::nullopt;
}

} // namespace qvn::delivery