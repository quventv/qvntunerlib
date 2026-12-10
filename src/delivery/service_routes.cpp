#include "delivery/service_routes.hpp"

#include <cstdint>
#include <stdexcept>
#include <string>
#include <utility>

#include "application/decimal_text.hpp"
#include "delivery/json_reply.hpp"
#include "delivery/service_documents.hpp"

namespace qvn::delivery {

namespace {

/// @brief The path of one channel, with its number as the only segment after the prefix.
constexpr std::string_view channel_pattern = R"(/api/v1/channels/([^/]+))";
constexpr std::string_view prefix = "/api/v1/channels/";

/// @brief Reads the channel number a path ends with.
/// @param text The text after the prefix.
/// @return The number, or nothing when the text is not a number from 1 to 4294967295 written in digits alone.
std::optional<std::uint32_t> number_of(std::string_view text)
{
    const auto number = application::DecimalText(text).as<std::uint32_t>();
    if (!number || *number == 0) { return std::nullopt; }
    return *number;
}

} // namespace

ServiceRoutes::ServiceRoutes(const application::LineupSource& lineup, std::shared_ptr<spdlog::logger> logger)
    : lineup_(lineup), logger_(std::move(logger))
{
    if (!logger_) { throw std::invalid_argument("service routes logger"); }
}

void ServiceRoutes::mount(httplib::Server& server, const BearerToken&)
{
    server.Get(std::string(channel_pattern), [this](const httplib::Request& request, httplib::Response& response) {
        const auto number = number_of(request.matches[1].str());
        if (!number) {
            SPDLOG_LOGGER_DEBUG(logger_, "A channel request named no valid number.");
            JsonReply(response).refuse(httplib::StatusCode::BadRequest_400, "channel.invalid");
            return;
        }
        for (const auto& listed : lineup_.services()) {
            if (listed.number == *number) {
                JsonReply(response).document(ServiceDocuments().channel(listed));
                return;
            }
        }
        SPDLOG_LOGGER_DEBUG(logger_, "A channel request named a number the line-up does not hold.");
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
