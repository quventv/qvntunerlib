#include "delivery/service_routes.hpp"

#include <cstdint>
#include <string>
#include <utility>

#include "application/channel_number.hpp"
#include "application/service_identity_text.hpp"
#include "delivery/json_reply.hpp"
#include "delivery/service_documents.hpp"
#include "domain/contract.hpp"

namespace qvn::delivery {

namespace {

/// @brief The path of one channel, with its number as the only segment after the prefix.
constexpr std::string_view channel_pattern = R"(/api/v1/channels/([^/]+))";
constexpr std::string_view prefix = "/api/v1/channels/";
constexpr std::string_view identity_path = "/api/v1/channels";

} // namespace

ServiceRoutes::ServiceRoutes(const application::LineupSource& lineup, std::shared_ptr<application::Diagnostics> diagnostics)
    : lineup_(lineup), diagnostics_(std::move(diagnostics))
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
        const application::NumberedService* found = nullptr;
        const auto services = lineup_.services();
        for (const auto& listed : services) {
            const auto& service = listed.service;
            const bool same = service.original_network == identity->original_network && service.transport_stream == identity->transport_stream && service.service == identity->service;
            if (same && (found == nullptr || listed.number < found->number)) { found = &listed; }
        }
        if (found == nullptr) {
            diagnostics_->debug("service.identity_unknown", "A channel request named a service the line-up does not hold.");
            JsonReply(response).refuse(httplib::StatusCode::NotFound_404, "channel.unknown");
            return;
        }
        JsonReply(response).document(ServiceDocuments().channel(*found));
    });
    server.Get(std::string(channel_pattern), [this](const httplib::Request& request, httplib::Response& response) {
        const auto number = application::ChannelNumber::from_text(request.matches[1].str());
        if (!number) {
            diagnostics_->debug("service.channel_invalid", "A channel request named no valid number.");
            JsonReply(response).refuse(httplib::StatusCode::BadRequest_400, "channel.invalid");
            return;
        }
        for (const auto& listed : lineup_.services()) {
            if (listed.number == number->value()) {
                JsonReply(response).document(ServiceDocuments().channel(listed));
                return;
            }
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
