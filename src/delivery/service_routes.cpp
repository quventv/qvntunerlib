#include "delivery/service_routes.hpp"

#include <cstdint>
#include <stdexcept>
#include <string>
#include <utility>

#include "application/channel_number.hpp"
#include "delivery/json_reply.hpp"
#include "delivery/service_documents.hpp"

namespace qvn::delivery {

namespace {

/// @brief The path of one channel, with its number as the only segment after the prefix.
constexpr std::string_view channel_pattern = R"(/api/v1/channels/([^/]+))";
constexpr std::string_view prefix = "/api/v1/channels/";

} // namespace

ServiceRoutes::ServiceRoutes(const application::LineupSource& lineup, std::shared_ptr<application::Diagnostics> diagnostics)
    : lineup_(lineup), diagnostics_(std::move(diagnostics))
{
    if (!diagnostics_) { throw std::invalid_argument("service routes diagnostics"); }
}

void ServiceRoutes::mount(httplib::Server& server, const BearerToken&)
{
    server.Get(std::string(channel_pattern), [this](const httplib::Request& request, httplib::Response& response) {
        const auto number = application::ChannelNumber::from_text(request.matches[1].str());
        if (!number) {
            diagnostics_->debug("service.channel_request_named_no", "A channel request named no valid number.");
            JsonReply(response).refuse(httplib::StatusCode::BadRequest_400, "channel.invalid");
            return;
        }
        for (const auto& listed : lineup_.services()) {
            if (listed.number == number->value()) {
                JsonReply(response).document(ServiceDocuments().channel(listed));
                return;
            }
        }
        diagnostics_->debug("service.channel_request_named_number", "A channel request named a number the line-up does not hold.");
        JsonReply(response).refuse(httplib::StatusCode::NotFound_404, "channel.unknown");
    });
}

std::optional<std::string_view> ServiceRoutes::log_route(const httplib::Request& request) const
{
    // One segment follows the prefix; deeper paths belong elsewhere.
    if (request.path.starts_with(prefix) && request.path.size() > prefix.size() && request.path.find('/', prefix.size()) == std::string::npos) {
        return "/api/v1/channels/<number>";
    }
    return std::nullopt;
}

} // namespace qvn::delivery
