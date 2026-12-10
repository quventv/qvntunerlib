#include "delivery/teletext_routes.hpp"

#include <algorithm>
#include <cstdint>
#include <format>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

#include "application/decimal_text.hpp"
#include "application/handled_exception.hpp"
#include "application/hex_text.hpp"
#include "delivery/json_text.hpp"
#include "delivery/teletext_feeds.hpp"

namespace qvn::delivery {

namespace {

using application::DecimalText;
using application::teletext::TeletextLease;
using application::teletext::TeletextOpenError;
using application::teletext::TeletextPageKey;

constexpr const char* json_type = "application/json";
constexpr const char* stream_type = "text/event-stream";

constexpr std::string_view channel_path = R"(/api/v1/channels/(\d{1,9})/teletext)";
constexpr std::string_view page_label = "([1-8][0-9a-fA-F]{2})";

std::string list_pattern() { return std::string(channel_path); }
std::string page_pattern() { return std::string(channel_path) + "/" + std::string(page_label) + "(?:/([0-9a-fA-F]{4}))?"; }
std::string events_pattern() { return std::string(channel_path) + "/events"; }
std::string subtitles_pattern() { return std::string(channel_path) + "/subtitles/" + std::string(page_label); }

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
    return httplib::StatusCode::ServiceUnavailable_503;
}

/// @brief Writes a refusal as the document every route of the native interface uses.
void refuse(httplib::Response& response, int status, std::string_view code)
{
    response.status = status;
    response.set_content(std::format(R"({{"code":{}}})", JsonText().quoted(code)), json_type);
}

/// @brief Refuses a request that found no free seat.
void refuse_busy(httplib::Response& response)
{
    refuse(response, httplib::StatusCode::ServiceUnavailable_503, "teletext.busy");
}

/// @brief Refuses a page number that cannot exist.
void refuse_page(httplib::Response& response)
{
    refuse(response, httplib::StatusCode::NotFound_404, "teletext.page_unknown");
}

/// @brief Reads the page number of a request: the magazine digit and the two hexadecimal digits.
/// @param text The three characters.
/// @param subcode The sub-code the key carries.
/// @return The key, or nothing for the filler page 0xFF.
std::optional<TeletextPageKey> page_of(std::string_view text, std::uint16_t subcode)
{
    const auto number = application::HexText(text.substr(1)).as<std::uint8_t>();
    if (!number.has_value() || *number == 0xFF) { return std::nullopt; }
    return TeletextPageKey{static_cast<std::uint8_t>(text.front() - '0'), *number, subcode};
}

/// @brief Takes a seat of a limit when a request asks for the wait it is for.
/// @param limit The limit.
/// @param asked Whether the request asks for it.
/// @return The seat, or nothing when none was asked for or none is free; `asked` tells which.
std::optional<SeatLimit::Seat> seat_if(SeatLimit& limit, bool asked)
{
    return asked ? limit.take() : std::optional<SeatLimit::Seat>();
}

} // namespace

TeletextRoutes::TeletextRoutes(application::teletext::TeletextSessions& sessions, std::shared_ptr<spdlog::logger> logger, TeletextRouteTimes times)
    : sessions_(sessions), logger_(std::move(logger)), times_(times), streams_(times.max_streams), waits_(times.max_waits),
      list_text_(list_pattern()), page_text_(page_pattern()), events_text_(events_pattern()), subtitles_text_(subtitles_pattern()),
      list_path_(list_text_), page_path_(page_text_), events_path_(events_text_), subtitles_path_(subtitles_text_)
{
    if (!logger_) { throw std::invalid_argument("teletext routes logger"); }
}

void TeletextRoutes::mount(httplib::Server& server, const BearerToken&)
{
    server.Get(list_text_, [this](const httplib::Request& request, httplib::Response& response) { list(request, response); });
    server.Get(page_text_, [this](const httplib::Request& request, httplib::Response& response) { page(request, response); });
    server.Get(events_text_, [this](const httplib::Request& request, httplib::Response& response) { events(request, response); });
    server.Get(subtitles_text_, [this](const httplib::Request& request, httplib::Response& response) { subtitles(request, response); });
}

std::optional<std::string_view> TeletextRoutes::log_route(const httplib::Request& request) const
{
    if (std::regex_match(request.path, list_path_)) { return "/api/v1/channels/<n>/teletext"; }
    if (std::regex_match(request.path, events_path_)) { return "/api/v1/channels/<n>/teletext/events"; }
    if (std::regex_match(request.path, subtitles_path_)) { return "/api/v1/channels/<n>/teletext/subtitles/<page>"; }
    if (std::regex_match(request.path, page_path_)) { return "/api/v1/channels/<n>/teletext/<page>"; }
    return std::nullopt;
}

std::optional<std::uint32_t> TeletextRoutes::channel_of(const httplib::Request& request, httplib::Response& response) const
{
    const auto number = DecimalText(request.matches[1].str()).as<std::uint32_t>();
    if (!number.has_value()) {
        refuse(response, httplib::StatusCode::NotFound_404, "channel.unknown");
        return std::nullopt;
    }
    if (!sessions_.carries(*number)) {
        diagnostic_.run([&] { SPDLOG_LOGGER_WARN(logger_, "Teletext of channel {} was refused: {}.", *number, application::teletext::code_of(TeletextOpenError::absent)); });
        refuse(response, httplib::StatusCode::NotFound_404, application::teletext::code_of(TeletextOpenError::absent));
        return std::nullopt;
    }
    return *number;
}

std::optional<TeletextLease> TeletextRoutes::open_channel(std::uint32_t channel, httplib::Response& response) const
{
    try {
        auto lease = sessions_.acquire(channel);
        if (lease.has_value()) {
            diagnostic_.run([&] { SPDLOG_LOGGER_DEBUG(logger_, "Teletext of channel {} was asked for.", channel); });
            return std::move(*lease);
        }
        diagnostic_.run([&] { SPDLOG_LOGGER_WARN(logger_, "Teletext of channel {} was refused: {}.", channel, application::teletext::code_of(lease.error())); });
        refuse(response, status_of(lease.error()), application::teletext::code_of(lease.error()));
    } catch (...) {
        diagnostic_.run([&] { SPDLOG_LOGGER_ERROR(logger_, "Teletext of channel {} could not be opened: {}.", channel, application::HandledException().text()); });
        refuse(response, httplib::StatusCode::ServiceUnavailable_503, "tuner.failed");
    }
    return std::nullopt;
}

std::chrono::milliseconds TeletextRoutes::wait_of(const httplib::Request& request) const
{
    const auto asked = DecimalText(request.get_param_value("wait")).as<std::uint32_t>();
    if (!asked.has_value()) { return std::chrono::milliseconds::zero(); }
    return std::min(std::chrono::milliseconds(*asked), times_.longest_wait);
}

void TeletextRoutes::list(const httplib::Request& request, httplib::Response& response) const
{
    const auto channel = channel_of(request, response);
    if (!channel.has_value()) { return; }
    const auto wait = wait_of(request);
    const bool waits = wait > std::chrono::milliseconds::zero();
    const auto seat = seat_if(waits_, waits);
    if (waits && !seat.has_value()) { return refuse_busy(response); }
    const auto lease = open_channel(*channel, response);
    if (!lease.has_value()) { return; }
    const auto& cache = (*lease)->cache();
    if (waits && cache.keys().empty()) { static_cast<void>(cache.wait_for_change(0, wait)); }
    const auto sequence = cache.sequence();
    response.set_content(TeletextDocuments().list(cache.keys(), sequence), json_type);
}

std::optional<application::teletext::TeletextPage> TeletextRoutes::wait_for_page(const application::teletext::TeletextPageCache& cache,
    const TeletextPageKey& wanted, bool exact, std::chrono::milliseconds wait) const
{
    const auto lookup = [&] { return exact ? cache.find(wanted) : cache.latest(wanted.magazine, wanted.page); };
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
    const bool exact = request.matches[3].matched;
    const std::uint16_t subcode = exact ? application::HexText(request.matches[3].str()).as<std::uint16_t>().value_or(0) : 0;
    const auto wanted = page_of(request.matches[2].str(), subcode);
    if (!wanted.has_value()) { return refuse_page(response); }
    const auto channel = channel_of(request, response);
    if (!channel.has_value()) { return; }
    const auto wait = wait_of(request);
    const bool waits = wait > std::chrono::milliseconds::zero();
    const auto seat = seat_if(waits_, waits);
    if (waits && !seat.has_value()) { return refuse_busy(response); }
    const auto lease = open_channel(*channel, response);
    if (!lease.has_value()) { return; }
    const auto found = wait_for_page((*lease)->cache(), *wanted, exact, wait);
    if (!found.has_value()) { return refuse_page(response); }
    response.set_content(TeletextDocuments().page(*found), json_type);
}

void TeletextRoutes::events(const httplib::Request& request, httplib::Response& response) const
{
    const auto channel = channel_of(request, response);
    if (!channel.has_value()) { return; }
    auto seat = streams_.take();
    if (!seat.has_value()) { return refuse_busy(response); }
    auto lease = open_channel(*channel, response);
    if (!lease.has_value()) { return; }
    auto feed = std::make_unique<TeletextEventFeed>((*lease)->cache(), times_.keep_alive);
    stream(response, std::move(*lease), std::move(*seat), std::move(feed));
}

void TeletextRoutes::subtitles(const httplib::Request& request, httplib::Response& response) const
{
    const auto wanted = page_of(request.matches[2].str(), 0);
    if (!wanted.has_value()) { return refuse_page(response); }
    const auto channel = channel_of(request, response);
    if (!channel.has_value()) { return; }
    auto seat = streams_.take();
    if (!seat.has_value()) { return refuse_busy(response); }
    auto lease = open_channel(*channel, response);
    if (!lease.has_value()) { return; }
    auto feed = std::make_unique<TeletextSubtitleFeed>((*lease)->cache(), wanted->magazine, wanted->page, times_.keep_alive);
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
    response.set_header("Cache-Control", "no-store");
    response.set_chunked_content_provider(stream_type, [this, held](std::size_t, httplib::DataSink& sink) {
        try {
            const FeedChunk chunk = held->feed->next();
            if (!chunk.text.empty() && !sink.write(chunk.text.data(), chunk.text.size())) { return false; }
            if (chunk.done) { sink.done(); }
            return true;
        } catch (...) {
            diagnostic_.run([&] { SPDLOG_LOGGER_ERROR(logger_, "A teletext stream could not continue: {}.", application::HandledException().text()); });
            return false;
        }
    });
}

} // namespace qvn::delivery