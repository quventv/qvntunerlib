#include "delivery/guide_routes.hpp"

#include <stdexcept>
#include <utility>

#include "application/guide_now.hpp"
#include "delivery/guide_documents.hpp"

namespace qvn::delivery {

namespace {

constexpr const char* json = "application/json";

}

GuideRoutes::GuideRoutes(const application::LineupSource& lineup, const application::GuideEventSource& events, const application::NetworkClock& network,
    std::function<std::chrono::sys_seconds()> clock, std::shared_ptr<spdlog::logger> logger)
    : lineup_(lineup), events_(events), network_(network), clock_(std::move(clock)), logger_(std::move(logger))
{
    if (!clock_ || !logger_) { throw std::invalid_argument("guide routes dependencies"); }
}

void GuideRoutes::mount(httplib::Server& server, const BearerToken&)
{
    server.Get("/api/v1/guide/now", [this](const httplib::Request&, httplib::Response& response) {
        const auto channels = lineup_.services();
        const auto events = events_.events();
        const auto answers = application::GuideNowReader().read(channels, events, clock_());
        SPDLOG_LOGGER_DEBUG(logger_, "The guide on the air was served for {} channels from {} events.", channels.size(), events.size());
        response.set_header("Cache-Control", "no-store");
        response.set_content(GuideDocuments().now(answers), json);
    });
    server.Get("/api/v1/guide/clock", [this](const httplib::Request&, httplib::Response& response) {
        const auto reading = network_.read();
        SPDLOG_LOGGER_DEBUG(logger_, "The clock comparison was served: known {}, suspect {}.", reading.has_value(), reading && reading->suspect());
        response.set_header("Cache-Control", "no-store");
        response.set_content(GuideDocuments().clock(reading), json);
    });
}

std::optional<std::string_view> GuideRoutes::log_route(const httplib::Request& request) const
{
    if (request.path == "/api/v1/guide/now") { return "/api/v1/guide/now"; }
    if (request.path == "/api/v1/guide/clock") { return "/api/v1/guide/clock"; }
    return std::nullopt;
}

} // namespace qvn::delivery
