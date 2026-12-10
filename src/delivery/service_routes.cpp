#include "delivery/service_routes.hpp"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <utility>

#include "delivery/service_documents.hpp"

namespace qvn::delivery {

namespace {

constexpr const char* json = "application/json";
constexpr std::string_view prefix = "/api/v1/channels/";

/// @brief Reads the channel number a path ends with.
/// @param text The text after the prefix.
/// @return The number, or nothing when the text is not a number from 1 to 4294967295 written in digits alone.
std::optional<std::uint32_t> number_of(std::string_view text)
{
    if (text.empty() || text.size() > 10 || !std::ranges::all_of(text, [](char each) { return each >= '0' && each <= '9'; })) {
        return std::nullopt;
    }
    std::uint32_t number = 0;
    const auto parsed = std::from_chars(text.data(), text.data() + text.size(), number);
    if (parsed.ec != std::errc{} || number == 0) { return std::nullopt; }
    return number;
}

} // namespace

ServiceRoutes::ServiceRoutes(const application::LineupSource& lineup, std::shared_ptr<spdlog::logger> logger)
    : lineup_(lineup), logger_(std::move(logger))
{
    if (!logger_) { throw std::invalid_argument("service routes logger"); }
}

void ServiceRoutes::mount(httplib::Server& server, const BearerToken&)
{
    server.Get(R"(/api/v1/channels/([^/]+))", [this](const httplib::Request& request, httplib::Response& response) {
        const auto number = number_of(request.matches[1].str());
        if (!number) {
            SPDLOG_LOGGER_DEBUG(logger_, "A channel request named no valid number.");
            response.status = httplib::StatusCode::BadRequest_400;
            response.set_content(R"({"code":"channel.invalid"})", json);
            return;
        }
        for (const auto& listed : lineup_.services()) {
            if (listed.number == *number) {
                response.set_content(ServiceDocuments().channel(listed), json);
                return;
            }
        }
        SPDLOG_LOGGER_DEBUG(logger_, "A channel request named a number the line-up does not hold.");
        response.status = httplib::StatusCode::NotFound_404;
        response.set_content(R"({"code":"channel.unknown"})", json);
    });
}

std::optional<std::string_view> ServiceRoutes::log_route(const httplib::Request& request) const
{
    // The route has one segment after the prefix; deeper paths belong to other groups.
    if (request.path.starts_with(prefix) && request.path.size() > prefix.size() && request.path.find('/', prefix.size()) == std::string::npos) {
        return "/api/v1/channels/<number>";
    }
    return std::nullopt;
}

} // namespace qvn::delivery
