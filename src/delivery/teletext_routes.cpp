#include "delivery/teletext_routes.hpp"

#include <algorithm>
#include <cstdint>
#include <format>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>

#include "application/channel_number.hpp"
#include "application/decimal_text.hpp"
#include "application/handled_exception.hpp"
#include "application/hex_text.hpp"
#include "delivery/json_reply.hpp"
#include "domain/contract.hpp"
#include "delivery/server_sent_events.hpp"

namespace qvn::delivery {

namespace {

using application::ChannelNumber;
using application::DecimalText;
using application::teletext::TeletextLease;
using application::teletext::TeletextOpenError;
using application::teletext::TeletextPageKey;

constexpr const char* stream_type = "text/event-stream";

constexpr std::string_view channel_path = R"(/api/v1/channels/([^/]+)/teletext)";
constexpr std::string_view page_label = "([1-8][0-9a-fA-F]{2})";

/// @brief Gets the status a refusal of a session answers with.
/// @param error The refusal.
/// @return 404 for a channel or teletext that is not there, 409 for a cancelled opening, 503 otherwise.
int status_of(TeletextOpenError error) noexcept
{
    switch (error) {
    case TeletextOpenError::absent:
    case TeletextOpenError::unknown_channel: return httplib::StatusCode::NotFound_404;
    case TeletextOpenError::cancelled: return httplib::StatusCode::Conflict_409;
    case TeletextOpenError::session_limit:
    case TeletextOpenError::tuner_busy:
    case TeletextOpenError::no_signal:
    case TeletextOpenError::plp_required:
    case TeletextOpenError::plp_unsupported:
    case TeletextOpenError::opening:
    case TeletextOpenError::failed: return httplib::StatusCode::ServiceUnavailable_503;
    }
    std::unreachable();
}

/// @brief Gets how loud a refusal of a session is logged: what a client causes is Debug, what the device causes is Warning.
/// @param error The refusal.
/// @return The level.
application::DiagnosticLevel level_of(TeletextOpenError error) noexcept
{
    switch (error) {
    case TeletextOpenError::absent:
    case TeletextOpenError::unknown_channel:
    case TeletextOpenError::cancelled:
    case TeletextOpenError::tuner_busy:
    case TeletextOpenError::plp_required:
    case TeletextOpenError::plp_unsupported: return application::DiagnosticLevel::debug;
    case TeletextOpenError::session_limit:
    case TeletextOpenError::no_signal:
    case TeletextOpenError::opening:
    case TeletextOpenError::failed: return application::DiagnosticLevel::warning;
    }
    std::unreachable();
}

/// @brief Writes the refusal of a session at the level its cause asks.
/// @param diagnostics The port.
/// @param level The level.
/// @param channel The channel.
/// @param code The code of the refusal.
void write_refusal(application::Diagnostics& diagnostics, application::DiagnosticLevel level, std::uint32_t channel, std::string_view code)
{
    constexpr std::string_view site = "teletext.channel_refused";
    switch (level) {
    case application::DiagnosticLevel::trace: diagnostics.trace(site, "Teletext of channel {} was refused: {}.", channel, code); return;
    case application::DiagnosticLevel::debug: diagnostics.debug(site, "Teletext of channel {} was refused: {}.", channel, code); return;
    case application::DiagnosticLevel::info: diagnostics.info(site, "Teletext of channel {} was refused: {}.", channel, code); return;
    case application::DiagnosticLevel::warning: diagnostics.warning(site, "Teletext of channel {} was refused: {}.", channel, code); return;
    case application::DiagnosticLevel::error: diagnostics.error(site, "Teletext of channel {} was refused: {}.", channel, code); return;
    }
    std::unreachable();
}

/// @brief Checks the port of the routes before anything is built on it.
/// @param diagnostics The port.
/// @return The port.
/// @pre The port is not null.
std::shared_ptr<application::Diagnostics> required(std::shared_ptr<application::Diagnostics> diagnostics)
{
    QVN_EXPECTS(diagnostics != nullptr);
    return diagnostics;
}

/// @brief Refuses a page number that cannot exist.
void refuse_page(httplib::Response& response)
{
    JsonReply(response).refuse(httplib::StatusCode::NotFound_404, "teletext.page_unknown");
}

/// @brief Refuses a request that found no free seat.
void refuse_busy(httplib::Response& response)
{
    JsonReply(response).refuse(httplib::StatusCode::ServiceUnavailable_503, "teletext.busy");
}

/// @brief Reads the page number of a request: the magazine digit and the two hexadecimal digits.
/// @param text The three characters.
/// @param subcode The sub-code the key carries.
/// @return The key, or nothing for the filler page 0xFF or digits that are not hexadecimal.
std::optional<TeletextPageKey> page_of(std::string_view text, std::uint16_t subcode)
{
    const auto number = application::HexText(text.substr(1)).as<std::uint8_t>();
    if (!number.has_value() || *number == 0xFF) { return std::nullopt; }
    return TeletextPageKey{static_cast<std::uint8_t>(text.front() - '0'), *number, subcode};
}

/// @brief Reads the wait a request asks for.
/// @param request The request.
/// @param times The longest wait.
/// @return The wait asked for, cut to the longest; zero when the request asks for none or for something that is not a number.
std::chrono::milliseconds wait_of(const httplib::Request& request, const TeletextRouteTimes& times)
{
    const auto asked = DecimalText(request.get_param_value("wait")).as<std::uint32_t>();
    if (!asked.has_value()) { return std::chrono::milliseconds::zero(); }
    return std::min(std::chrono::milliseconds(*asked), times.longest_wait);
}

/// @brief Writes what a step of a feed gives.
/// @param sink Where the response goes.
/// @param outcome The step.
/// @return `false` when the client has gone.
bool write_step(httplib::DataSink& sink, const FeedOutcome& outcome)
{
    return std::visit(
        [&sink]([[maybe_unused]] const auto& step) {
            using Step = std::decay_t<decltype(step)>;
            std::string text;
            if constexpr (std::is_same_v<Step, FeedIdle>) { text = ServerSentEvents().keep_alive(); }
            else { text = step.text; }
            if (!text.empty() && !sink.write(text.data(), text.size())) { return false; }
            if constexpr (std::is_same_v<Step, FeedEnd>) { sink.done(); }
            return true;
        },
        outcome);
}

} // namespace

PageWait::PageWait(const httplib::Request& request, const TeletextRouteTimes& times, SeatLimit& seats)
    : duration_(wait_of(request, times)), seat_(waits() ? seats.take() : std::optional<SeatLimit::Seat>())
{
}

void PageWait::refuse(httplib::Response& response) const
{
    refuse_busy(response);
}

TeletextRoutes::TeletextRoutes(application::teletext::TeletextSessions& sessions, std::shared_ptr<application::Diagnostics> diagnostics, TeletextRouteTimes times)
    : diagnostics_(required(std::move(diagnostics))), sessions_(sessions), times_(times), streams_(times.max_streams), waits_(times.max_waits)
{
    const std::string channel(channel_path);
    routes_.emplace_back(channel, "/api/v1/channels/<n>/teletext", &TeletextRoutes::list);
    routes_.emplace_back(channel + "/events", "/api/v1/channels/<n>/teletext/events", &TeletextRoutes::events);
    routes_.emplace_back(channel + "/subtitles/" + std::string(page_label), "/api/v1/channels/<n>/teletext/subtitles/<page>", &TeletextRoutes::subtitles);
    routes_.emplace_back(channel + "/" + std::string(page_label) + "(?:/([0-9a-fA-F]{4}))?", "/api/v1/channels/<n>/teletext/<page>", &TeletextRoutes::page);
}

void TeletextRoutes::mount(httplib::Server& server, const BearerToken&)
{
    for (const Route& route : routes_) {
        server.Get(route.pattern, [this, handler = route.handler](const httplib::Request& request, httplib::Response& response) { (this->*handler)(request, response); });
    }
}

std::optional<std::string_view> TeletextRoutes::log_route(const httplib::Request& request) const
{
    const auto found = std::ranges::find_if(routes_, [&request](const Route& route) { return std::regex_match(request.path, route.matcher); });
    if (found == routes_.end()) { return std::nullopt; }
    return found->logged;
}

std::optional<std::uint32_t> TeletextRoutes::channel_of(const httplib::Request& request, httplib::Response& response) const
{
    const auto number = ChannelNumber::from_text(request.matches[1].str());
    if (!number.has_value()) {
        JsonReply(response).refuse(httplib::StatusCode::BadRequest_400, "channel.invalid");
        return std::nullopt;
    }
    const std::uint32_t channel = number->value();
    if (!sessions_.carries(channel)) {
        diagnostics_->debug("teletext.channel_refused", "Teletext of channel {} was refused: {}.", channel, application::teletext::code_of(TeletextOpenError::absent));
        JsonReply(response).refuse(httplib::StatusCode::NotFound_404, application::teletext::code_of(TeletextOpenError::absent));
        return std::nullopt;
    }
    return channel;
}

std::optional<TeletextLease> TeletextRoutes::open_channel(std::uint32_t channel, httplib::Response& response) const
{
    try {
        auto lease = sessions_.acquire(channel);
        if (lease.has_value()) {
            diagnostics_->debug("teletext.channel_asked", "Teletext of channel {} was asked for.", channel);
            return std::move(*lease);
        }
        const auto code = application::teletext::code_of(lease.error());
        write_refusal(*diagnostics_, level_of(lease.error()), channel, code);
        JsonReply(response).refuse(status_of(lease.error()), code);
    } catch (...) {
        diagnostics_->error("teletext.open_failed", "Teletext of channel {} could not be opened: {}.", channel, application::HandledException().text());
        JsonReply(response).refuse(httplib::StatusCode::ServiceUnavailable_503, "tuner.failed");
    }
    return std::nullopt;
}

std::optional<TeletextRoutes::Admitted> TeletextRoutes::admit(const httplib::Request& request, httplib::Response& response) const
{
    const auto channel = channel_of(request, response);
    if (!channel.has_value()) { return std::nullopt; }
    PageWait wait(request, times_, waits_);
    if (!wait.admitted()) {
        wait.refuse(response);
        return std::nullopt;
    }
    auto lease = open_channel(*channel, response);
    if (!lease.has_value()) { return std::nullopt; }
    return Admitted{std::move(*lease), std::move(wait)};
}

void TeletextRoutes::list(const httplib::Request& request, httplib::Response& response) const
{
    const auto admitted = admit(request, response);
    if (!admitted.has_value()) { return; }
    const auto& cache = admitted->lease->cache();
    if (admitted->wait.waits() && cache.keys().empty()) { static_cast<void>(cache.wait_for_change(0, admitted->wait.duration())); }
    const auto sequence = cache.sequence();
    JsonReply(response).document(TeletextDocuments().list(cache.keys(), sequence));
}

std::optional<application::teletext::TeletextPage> TeletextRoutes::wait_for_page(const application::teletext::TeletextPageCache& cache,
    const TeletextPageKey& wanted, PageMatch match, std::chrono::milliseconds wait) const
{
    const auto lookup = [&] { return match == PageMatch::exact ? cache.find(wanted) : cache.latest(wanted.magazine, wanted.page); };
    const auto deadline = std::chrono::steady_clock::now() + wait;
    auto sequence = cache.sequence();
    auto found = lookup();
    while (!found.has_value() && !cache.closed()) {
        const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now());
        if (remaining <= std::chrono::milliseconds::zero()) { break; }
        static_cast<void>(cache.wait_for_change(sequence, std::min(remaining, times_.keep_alive)));
        sequence = cache.sequence();
        found = lookup();
    }
    return found;
}

void TeletextRoutes::page(const httplib::Request& request, httplib::Response& response) const
{
    const PageMatch match = request.matches[3].matched ? PageMatch::exact : PageMatch::latest;
    const std::optional<std::uint16_t> subcode = match == PageMatch::exact ? application::HexText(request.matches[3].str()).as<std::uint16_t>() : std::optional<std::uint16_t>(0);
    const auto wanted = subcode.has_value() ? page_of(request.matches[2].str(), *subcode) : std::nullopt;
    if (!wanted.has_value()) { return refuse_page(response); }
    const auto admitted = admit(request, response);
    if (!admitted.has_value()) { return; }
    const auto found = wait_for_page(admitted->lease->cache(), *wanted, match, admitted->wait.duration());
    if (!found.has_value()) { return refuse_page(response); }
    JsonReply(response).document(TeletextDocuments().page(*found));
}

void TeletextRoutes::events(const httplib::Request& request, httplib::Response& response) const
{
    open_stream(request, response, [this](const application::teletext::TeletextPageCache& cache) {
        return std::make_unique<TeletextEventFeed>(cache, times_.keep_alive);
    });
}

void TeletextRoutes::subtitles(const httplib::Request& request, httplib::Response& response) const
{
    const auto wanted = page_of(request.matches[2].str(), 0);
    if (!wanted.has_value()) { return refuse_page(response); }
    open_stream(request, response, [this, wanted](const application::teletext::TeletextPageCache& cache) {
        return std::make_unique<TeletextSubtitleFeed>(cache, wanted->magazine, wanted->page, times_.keep_alive);
    });
}

void TeletextRoutes::open_stream(const httplib::Request& request, httplib::Response& response, const FeedFactory& make_feed) const
{
    const auto channel = channel_of(request, response);
    if (!channel.has_value()) { return; }
    auto seat = streams_.take();
    if (!seat.has_value()) { return refuse_busy(response); }
    auto lease = open_channel(*channel, response);
    if (!lease.has_value()) { return; }
    auto feed = make_feed((*lease)->cache());
    stream(response, std::move(*lease), std::move(*seat), std::move(feed));
}

void TeletextRoutes::stream(httplib::Response& response, TeletextLease lease, SeatLimit::Seat seat, std::unique_ptr<TeletextFeed> feed) const
{
    /// What an open stream holds: the session, the seat and the feed, given up in that order backwards when the response is destroyed.
    struct Held {
        TeletextLease lease;
        SeatLimit::Seat seat;
        std::unique_ptr<TeletextFeed> feed;
    };
    const auto held = std::make_shared<Held>(Held{std::move(lease), std::move(seat), std::move(feed)});
    JsonReply(response).uncached();
    response.set_chunked_content_provider(stream_type, [this, held](std::size_t, httplib::DataSink& sink) {
        try {
            return write_step(sink, held->feed->next());
        } catch (...) {
            diagnostics_->error("teletext.stream_failed", "A teletext stream could not continue: {}.", application::HandledException().text());
            return false;
        }
    });
}

} // namespace qvn::delivery