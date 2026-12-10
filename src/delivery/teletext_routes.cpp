#include "delivery/teletext_routes.hpp"

#include <algorithm>
#include <format>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "application/decimal_text.hpp"
#include "application/handled_exception.hpp"
#include "application/teletext/subtitle_extractor.hpp"
#include "application/hex_text.hpp"
#include "delivery/json_text.hpp"

namespace qvn::delivery {

namespace {

using application::DecimalText;
using application::teletext::TeletextLease;
using application::teletext::TeletextOpenError;
using application::teletext::TeletextPageKey;

constexpr const char* json = "application/json";
constexpr const char* stream = "text/event-stream";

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
    case TeletextOpenError::failed: return httplib::StatusCode::ServiceUnavailable_503;
    }
    return httplib::StatusCode::ServiceUnavailable_503;
}

/// @brief Writes a refusal as the document every route of the native interface uses.
void refuse(httplib::Response& response, int status, std::string_view code)
{
    response.status = status;
    response.set_content(std::format(R"({{"code":{}}})", JsonText().quoted(code)), json);
}

/// @brief Reads the page number of a request: the magazine digit and the two hexadecimal digits.
/// @param text The three characters.
/// @return The key without a sub-code, or nothing for the filler page 0xFF.
std::optional<TeletextPageKey> page_of(std::string_view text, std::uint16_t subcode)
{
    const auto number = application::HexText(text.substr(1)).as<std::uint8_t>();
    if (!number.has_value() || *number == 0xFF) { return std::nullopt; }
    return TeletextPageKey{static_cast<std::uint8_t>(text.front() - '0'), *number, subcode};
}

/// @brief Writes one event of a stream.
std::string event_of(std::string_view name, const std::string& data)
{
    return std::format("event: {}\ndata: {}\n\n", name, data);
}

constexpr std::string_view comment = ": keep-alive\n\n";

/// @brief Refuses a request that found no free seat.
void refuse_busy(httplib::Response& response)
{
    refuse(response, httplib::StatusCode::ServiceUnavailable_503, "teletext.busy");
}

} // namespace

TeletextRoutes::TeletextRoutes(application::teletext::TeletextSessions& sessions, std::shared_ptr<spdlog::logger> logger, TeletextRouteTimes times)
    : sessions_(sessions), logger_(std::move(logger)), times_(times), streams_(times.max_streams), waits_(times.max_waits), list_text_(list_pattern()), page_text_(page_pattern()), events_text_(events_pattern()),
      subtitles_text_(subtitles_pattern()), list_path_(list_text_), page_path_(page_text_), events_path_(events_text_), subtitles_path_(subtitles_text_)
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

std::optional<TeletextLease> TeletextRoutes::open_channel(const httplib::Request& request, httplib::Response& response) const
{
    const auto number = DecimalText(request.matches[1].str()).as<std::uint32_t>();
    if (!number.has_value()) {
        refuse(response, httplib::StatusCode::NotFound_404, "channel.unknown");
        return std::nullopt;
    }
    try {
        auto lease = sessions_.acquire(*number);
        if (lease.has_value()) {
            diagnostic_.run([&] { SPDLOG_LOGGER_DEBUG(logger_, "Teletext of channel {} was asked for.", *number); });
            return std::move(*lease);
        }
        diagnostic_.run([&] { SPDLOG_LOGGER_WARN(logger_, "Teletext of channel {} was refused: {}.", *number, application::teletext::code_of(lease.error())); });
        refuse(response, status_of(lease.error()), application::teletext::code_of(lease.error()));
    } catch (...) {
        diagnostic_.run([&] { SPDLOG_LOGGER_ERROR(logger_, "Teletext of channel {} could not be opened: {}.", *number, application::HandledException().text()); });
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
    const auto wait = wait_of(request);
    const auto seat = wait > std::chrono::milliseconds::zero() ? waits_.take() : std::optional<SeatLimit::Seat>();
    if (wait > std::chrono::milliseconds::zero() && !seat.has_value()) { return refuse_busy(response); }
    auto lease = open_channel(request, response);
    if (!lease.has_value()) { return; }
    const auto& cache = (*lease)->cache();
    if (wait > std::chrono::milliseconds::zero() && cache.keys().empty()) { static_cast<void>(cache.wait_for_change(0, wait)); }
    const auto sequence = cache.sequence();
    response.set_content(TeletextDocuments().list(cache.keys(), sequence), json);
}

void TeletextRoutes::page(const httplib::Request& request, httplib::Response& response) const
{
    const std::uint16_t subcode = request.matches[3].matched ? application::HexText(request.matches[3].str()).as<std::uint16_t>().value_or(0) : 0;
    const auto wanted = page_of(request.matches[2].str(), subcode);
    if (!wanted.has_value()) {
        refuse(response, httplib::StatusCode::NotFound_404, "teletext.page_unknown");
        return;
    }
    const auto wait = wait_of(request);
    const auto seat = wait > std::chrono::milliseconds::zero() ? waits_.take() : std::optional<SeatLimit::Seat>();
    if (wait > std::chrono::milliseconds::zero() && !seat.has_value()) { return refuse_busy(response); }
    auto lease = open_channel(request, response);
    if (!lease.has_value()) { return; }
    const auto& cache = (*lease)->cache();
    const auto lookup = [&] { return request.matches[3].matched ? cache.find(*wanted) : cache.latest(wanted->magazine, wanted->page); };
    const auto deadline = std::chrono::steady_clock::now() + wait;
    auto sequence = cache.sequence();
    auto found = lookup();
    while (!found.has_value() && !cache.closed()) {
        const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now());
        if (remaining <= std::chrono::milliseconds::zero()) { break; }
        static_cast<void>(cache.wait_for_change(sequence, std::min(remaining, std::chrono::milliseconds(1000))));
        sequence = cache.sequence();
        found = lookup();
    }
    if (!found.has_value()) {
        refuse(response, httplib::StatusCode::NotFound_404, "teletext.page_unknown");
        return;
    }
    response.set_content(TeletextDocuments().page(*found), json);
}

void TeletextRoutes::events(const httplib::Request& request, httplib::Response& response) const
{
    auto seat = streams_.take();
    if (!seat.has_value()) { return refuse_busy(response); }
    auto opened = open_channel(request, response);
    if (!opened.has_value()) { return; }
    auto lease = std::make_shared<TeletextLease>(std::move(*opened));
    const auto held = std::make_shared<SeatLimit::Seat>(std::move(*seat));
    response.set_header("Cache-Control", "no-store");
    response.set_chunked_content_provider(stream, [this, lease, held, seen = (*lease)->cache().sequence(), first = true](std::size_t, httplib::DataSink& sink) mutable {
        try {
            const auto& cache = (*lease)->cache();
            const TeletextDocuments documents;
            std::string out;
            if (first) {
                first = false;
                out += event_of("open", std::format(R"({{"sequence":{}}})", seen));
            }
            if (cache.wait_for_change(seen, times_.keep_alive)) {
                const auto changes = cache.changes_after(seen);
                seen = changes.sequence;
                if (changes.missed) { out += event_of("missed", "{}"); }
                for (const auto& change : changes.changes) { out += event_of("page", documents.change(change.key, change.sequence)); }
            } else if (cache.closed()) {
                if (!out.empty()) { static_cast<void>(sink.write(out.data(), out.size())); }
                sink.done();
                return true;
            } else if (out.empty()) {
                out = std::string(comment);
            }
            return sink.write(out.data(), out.size());
        } catch (...) {
            diagnostic_.run([&] { SPDLOG_LOGGER_ERROR(logger_, "A teletext event stream could not continue: {}.", application::HandledException().text()); });
            return false;
        }
    });
}

void TeletextRoutes::subtitles(const httplib::Request& request, httplib::Response& response) const
{
    const auto wanted = page_of(request.matches[2].str(), 0);
    if (!wanted.has_value()) {
        refuse(response, httplib::StatusCode::NotFound_404, "teletext.page_unknown");
        return;
    }
    auto seat = streams_.take();
    if (!seat.has_value()) { return refuse_busy(response); }
    auto opened = open_channel(request, response);
    if (!opened.has_value()) { return; }

    struct Cues final : application::teletext::TeletextCueSink {
        void cue(const application::teletext::TeletextCue& found) override { waiting.push_back(found); }
        std::vector<application::teletext::TeletextCue> waiting;
    };
    struct Stream {
        Stream(TeletextLease held, SeatLimit::Seat taken, const TeletextPageKey& chosen)
            : lease(std::move(held)), seat(std::move(taken)), key(chosen), seen(lease->cache().sequence()), extractor(chosen.magazine, chosen.page, cues, stats)
        {
        }

        TeletextLease lease;
        SeatLimit::Seat seat;
        TeletextPageKey key;
        std::uint64_t seen;
        Cues cues;
        application::teletext::TeletextCueStats stats;
        application::teletext::TeletextSubtitleExtractor extractor;
        bool flushed = false;
    };
    auto state = std::make_shared<Stream>(std::move(*opened), std::move(*seat), *wanted);
    response.set_header("Cache-Control", "no-store");
    response.set_chunked_content_provider(stream, [this, state, first = true](std::size_t, httplib::DataSink& sink) mutable {
        try {
            const auto& cache = state->lease->cache();
            const TeletextDocuments documents;
            std::string out;
            if (first) {
                first = false;
                out += event_of("open", std::format(R"({{"page":{}}})", JsonText().quoted(documents.label(state->key.magazine, state->key.page))));
            }
            const bool changed = cache.wait_for_change(state->seen, times_.keep_alive);
            if (changed) {
                const auto changes = cache.changes_after(state->seen);
                state->seen = changes.sequence;
                for (const auto& change : changes.changes) {
                    if (change.key.magazine != state->key.magazine || change.key.page != state->key.page) { continue; }
                    if (const auto stored = cache.find(change.key)) { state->extractor.page(*stored); }
                }
            } else if (cache.closed() && !state->flushed) {
                state->extractor.flush();
                state->flushed = true;
            }
            for (const auto& cue : state->cues.waiting) { out += event_of("cue", documents.cue(cue)); }
            state->cues.waiting.clear();
            if (!changed && cache.closed() && state->flushed) {
                if (!out.empty()) { static_cast<void>(sink.write(out.data(), out.size())); }
                sink.done();
                return true;
            }
            if (out.empty()) { out = std::string(comment); }
            return sink.write(out.data(), out.size());
        } catch (...) {
            diagnostic_.run([&] { SPDLOG_LOGGER_ERROR(logger_, "A teletext subtitle stream could not continue: {}.", application::HandledException().text()); });
            return false;
        }
    });
}

} // namespace qvn::delivery