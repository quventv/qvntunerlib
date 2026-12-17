#include "delivery/service_routes.hpp"

#include <cstdint>
#include <string>
#include <utility>

#include "application/channel_number.hpp"
#include "application/service_identity_text.hpp"
#include "delivery/channel_lookup.hpp"
#include "delivery/json_reply.hpp"
#include "delivery/service_documents.hpp"
#include "domain/contract.hpp"

namespace qvn::delivery {

namespace {

/// @brief The path of one channel, with its number as the only segment after the prefix.
constexpr std::string_view channel_pattern = R"(/api/v1/channels/([^/]+))";
/// @brief What the path of a channel starts with.
constexpr std::string_view prefix = "/api/v1/channels/";
/// @brief The path that looks a channel up by its identity.
constexpr std::string_view identity_path = "/api/v1/channels";

} // namespace

ServiceRoutes::ServiceRoutes(const application::LineupSource& lineup, const application::LogoCatalogue& logos, std::shared_ptr<application::Diagnostics> diagnostics)
    : lineup_(lineup), logos_(logos), diagnostics_(std::move(diagnostics))
{
    QVN_EXPECTS(diagnostics_ != nullptr);
}

void ServiceRoutes::mount(httplib::Server& server, const BearerToken&)
{
    server.Get(std::string(identity_path), [this](const httplib::Request& request, httplib::Response& response) {
        const auto identity = request.has_param("service") ? application::ServiceIdentityText::from_text(request.get_param_value("service")) : std::nullopt;
        if (!identity) {
            diagnostics_->debug("service.identity_invalid", "A channel request named no valid service identity.");
            JsonReply(response).refuse(httplib::StatusCode::BadRequest_400, "channel.invalid_identity");
            return;
        }
        const auto found = ChannelLookup(lineup_).by_identity(*identity);
        if (!found) {
            diagnostics_->debug("service.identity_unknown", "A channel request named a service the line-up does not hold.");
            JsonReply(response).refuse(httplib::StatusCode::NotFound_404, "channel.unknown");
            return;
        }
        JsonReply(response).document(ServiceDocuments().channel(*found, logos_));
    });
    server.Get(std::string(channel_pattern), [this](const httplib::Request& request, httplib::Response& response) {
        const auto number = application::ChannelNumber::from_text(request.matches[1].str());
        if (!number) {
            diagnostics_->debug("service.channel_invalid", "A channel request named no valid number.");
            JsonReply(response).refuse(httplib::StatusCode::BadRequest_400, "channel.invalid");
            return;
        }
        if (const auto listed = ChannelLookup(lineup_).by_number(number->value())) {
            JsonReply(response).document(ServiceDocuments().channel(*listed, logos_));
            return;
        }
        diagnostics_->debug("service.channel_unknown", "A channel request named a number the line-up does not hold.");
        JsonReply(response).refuse(httplib::StatusCode::NotFound_404, "channel.unknown");
    });
}

std::optional<std::string_view> ServiceRoutes::log_route(const httplib::Request& request) const
{
    if (request.path == identity_path) { return identity_path; }
    // One segment follows the prefix; deeper paths belong elsewhere.
    if (request.path.starts_with(prefix) && request.path.size() > prefix.size() && request.path.find('/', prefix.size()) == std::string::npos) {
        return "/api/v1/channels/<number>";
    }
    return std::nullopt;
}

} // namespace qvn::delivery
