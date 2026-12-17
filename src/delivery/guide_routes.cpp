#include "delivery/guide_routes.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "application/channel_number.hpp"
#include "application/decimal_text.hpp"
#include "application/guide_now.hpp"
#include "application/guide_window.hpp"
#include "delivery/guide_documents.hpp"
#include "delivery/json_reply.hpp"
#include "domain/contract.hpp"

namespace qvn::delivery {

namespace {

/// @brief The path of the guide on the air.
constexpr std::string_view now_path = "/api/v1/guide/now";
/// @brief The path of the comparison of the local clock with the broadcast time.
constexpr std::string_view clock_path = "/api/v1/guide/clock";
/// @brief The path of the events of one channel in a window.
constexpr std::string_view window_path = "/api/v1/guide";

/// @brief Reads an instant in Unix seconds from a parameter of a request.
/// @param request The request.
/// @param name The name of the parameter.
/// @return The instant, or nothing when the parameter is missing, repeated or not made of digits alone.
std::optional<std::chrono::sys_seconds> instant_param(const httplib::Request& request, const char* name)
{
    if (request.get_param_value_count(name) != 1) { return std::nullopt; }
    const auto seconds = application::DecimalText(request.get_param_value(name)).as<std::int64_t>();
    if (!seconds) { return std::nullopt; }
    return std::chrono::sys_seconds(std::chrono::seconds(*seconds));
}

} // namespace

GuideRoutes::GuideRoutes(const application::LineupSource& lineup, const application::GuideEventSource& events, const application::NetworkClock& network,
    const application::WallClock& clock, std::shared_ptr<application::Diagnostics> diagnostics)
    : lineup_(lineup), events_(events), network_(network), clock_(clock), diagnostics_(std::move(diagnostics))
{
    QVN_EXPECTS(diagnostics_ != nullptr);
}

void GuideRoutes::mount(httplib::Server& server, const BearerToken&)
{
    server.Get(std::string(now_path), [this](const httplib::Request&, httplib::Response& response) {
        const auto channels = lineup_.services();
        const auto answers = application::GuideNowReader().read_from(channels, events_, clock_.now());
        diagnostics_->debug("guide.now_served", "The guide on the air was served for {} channels.", channels.size());
        const JsonReply reply(response);
        reply.uncached();
        reply.document(GuideDocuments().now(answers));
    });
    server.Get(std::string(window_path), [this](const httplib::Request& request, httplib::Response& response) { serve_window(request, response); });
    server.Get(std::string(clock_path), [this](const httplib::Request&, httplib::Response& response) {
        const auto reading = network_.read();
        diagnostics_->debug("guide.clock_served", "The clock comparison was served: known {}, suspect {}.", reading.has_value(), reading && reading->suspect());
        const JsonReply reply(response);
        reply.uncached();
        reply.document(GuideDocuments().clock(reading));
    });
}

void GuideRoutes::serve_window(const httplib::Request& request, httplib::Response& response) const
{
    const JsonReply reply(response);
    reply.uncached();
    const auto number = request.has_param("channel") ? application::ChannelNumber::from_text(request.get_param_value("channel")) : std::unexpected(application::ChannelNumberError::digits);
    if (!number) {
        diagnostics_->debug("guide.window_channel_invalid", "A guide window request named no valid channel number.");
        reply.refuse(httplib::StatusCode::BadRequest_400, "channel.invalid");
        return;
    }
    const auto from = instant_param(request, "from");
    const auto to = instant_param(request, "to");
    const auto window = from && to ? application::GuideWindow::make(*from, *to) : std::unexpected(application::GuideWindowError::reversed);
    if (!window) {
        diagnostics_->debug("guide.window_invalid", "A guide window request named no valid window.");
        reply.refuse(httplib::StatusCode::BadRequest_400, "guide.invalid_window");
        return;
    }
    const auto channels = lineup_.services();
    const auto channel = std::ranges::find(channels, number->value(), &application::NumberedService::number);
    if (channel == channels.end()) {
        diagnostics_->debug("guide.window_channel_unknown", "A guide window request named a channel the line-up does not hold.");
        reply.refuse(httplib::StatusCode::NotFound_404, "channel.unknown");
        return;
    }
    const auto events = application::GuideWindowReader().read(*channel, events_, *window);
    diagnostics_->debug("guide.window_served", "A guide window was served: {} events.", events.size());
    reply.document(GuideDocuments().window(events));
}

std::optional<std::string_view> GuideRoutes::log_route(const httplib::Request& request) const
{
    if (request.path == window_path) { return window_path; }
    if (request.path == now_path) { return now_path; }
    if (request.path == clock_path) { return clock_path; }
    return std::nullopt;
}

} // namespace qvn::delivery
