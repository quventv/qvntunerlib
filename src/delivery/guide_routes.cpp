#include "delivery/guide_routes.hpp"

#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

#include "application/guide_now.hpp"
#include "delivery/guide_documents.hpp"
#include "delivery/json_reply.hpp"

namespace qvn::delivery {

namespace {

/// @brief The path of the guide on the air.
constexpr std::string_view now_path = "/api/v1/guide/now";
/// @brief The path of the comparison of the local clock with the broadcast time.
constexpr std::string_view clock_path = "/api/v1/guide/clock";

}

GuideRoutes::GuideRoutes(const application::LineupSource& lineup, const application::GuideEventSource& events, const application::NetworkClock& network,
    std::function<std::chrono::sys_seconds()> clock, std::shared_ptr<spdlog::logger> logger)
    : lineup_(lineup), events_(events), network_(network), clock_(std::move(clock)), logger_(std::move(logger))
{
    if (!clock_ || !logger_) { throw std::invalid_argument("guide routes dependencies"); }
}

void GuideRoutes::mount(httplib::Server& server, const BearerToken&)
{
    server.Get(std::string(now_path), [this](const httplib::Request&, httplib::Response& response) {
        const auto channels = lineup_.services();
        const auto events = events_.events();
        const auto answers = application::GuideNowReader().read(channels, events, clock_());
        SPDLOG_LOGGER_DEBUG(logger_, "The guide on the air was served for {} channels from {} events.", channels.size(), events.size());
        const JsonReply reply(response);
        reply.uncached();
        reply.document(GuideDocuments().now(answers));
    });
    server.Get(std::string(clock_path), [this](const httplib::Request&, httplib::Response& response) {
        const auto reading = network_.read();
        SPDLOG_LOGGER_DEBUG(logger_, "The clock comparison was served: known {}, suspect {}.", reading.has_value(), reading && reading->suspect());
        const JsonReply reply(response);
        reply.uncached();
        reply.document(GuideDocuments().clock(reading));
    });
}

std::optional<std::string_view> GuideRoutes::log_route(const httplib::Request& request) const
{
    if (request.path == now_path) { return now_path; }
    if (request.path == clock_path) { return clock_path; }
    return std::nullopt;
}

} // namespace qvn::delivery
