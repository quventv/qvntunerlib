#pragma once

#include <chrono>
#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <regex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "application/diagnostics.hpp"
#include "application/teletext/teletext_sessions.hpp"
#include "delivery/route_group.hpp"
#include "delivery/seat_limit.hpp"
#include "delivery/teletext_documents.hpp"
#include "delivery/teletext_feeds.hpp"

namespace qvn::delivery {

/// @brief Holds the times and limits of the teletext routes.
struct TeletextRouteTimes {
    /// @brief The longest a request may ask to wait for a page, with `wait`.
    std::chrono::milliseconds longest_wait{10'000};
    /// @brief How often an idle event stream sends a comment, so a closed connection is noticed.
    std::chrono::milliseconds keep_alive{15'000};
    /// @brief How many event and subtitle streams may be open at once, each holding a worker of the frontend.
    std::size_t max_streams = 4;
    /// @brief How many requests may wait for a page at once with `wait`, each holding a worker of the frontend.
    std::size_t max_waits = 4;
};

/// @brief The wait a request asks for with `wait=<ms>`, and the seat it needs while it waits.
/// @details It is made from the request. A request that asks for no wait needs no seat and is always admitted; one that does is
/// admitted only while a seat is free, and keeps the seat until the object is destroyed.
class PageWait final {
public:
    /// @brief Reads the wait of a request and takes its seat.
    /// @param request The request.
    /// @param times The longest wait; a longer one is cut to it.
    /// @param seats The limit of the requests that wait.
    PageWait(const httplib::Request& request, const TeletextRouteTimes& times, SeatLimit& seats);

    PageWait(PageWait&&) = default;
    PageWait& operator=(PageWait&&) = delete;
    PageWait(const PageWait&) = delete;
    PageWait& operator=(const PageWait&) = delete;

    /// @brief Gets whether the request waits at all.
    /// @return `true` if it asked for a wait.
    [[nodiscard]] bool waits() const noexcept { return duration_ > std::chrono::milliseconds::zero(); }

    /// @brief Gets the length of the wait.
    /// @return The wait, zero when none was asked for.
    [[nodiscard]] std::chrono::milliseconds duration() const noexcept { return duration_; }

    /// @brief Tells whether the request may go on.
    /// @return `false` when it asked for a wait and no seat was free.
    [[nodiscard]] bool admitted() const noexcept { return !waits() || seat_.has_value(); }

    /// @brief Answers a request that was not admitted with 503 `teletext.busy`.
    /// @param response The response to fill.
    void refuse(httplib::Response& response) const;

private:
    /// @brief The wait asked for.
    std::chrono::milliseconds duration_;
    /// @brief The seat taken while the request waits, or nothing.
    std::optional<SeatLimit::Seat> seat_;
};

/// @brief Serves the teletext of the channels of the line-up.
/// @details Every route asks the table of sessions for the session of the channel, which opens the channel as one more
/// viewer of its multiplex on the first request and shares it afterwards. The routes only read, so they ask for no token.
/// An event stream holds one worker of the frontend for as long as it is open, and a request that waits holds one for the
/// wait; both are limited, and a request past the limit is refused with 503 `teletext.busy`.
class TeletextRoutes final : public RouteGroup {
public:
    /// @brief Makes the group.
    /// @param sessions The table of sessions; it must outlive the group.
    /// @param diagnostics The port the refusals and failures are written to.
    /// @param times The times and limits of the routes.
    /// @pre The port is not null.
    TeletextRoutes(application::teletext::TeletextSessions& sessions, std::shared_ptr<application::Diagnostics> diagnostics, TeletextRouteTimes times = {});

    /// @brief Mounts the routes: `GET /api/v1/channels/<n>/teletext` lists the pages held, `.../teletext/<page>[/<subcode>]`
    /// gives a page, `.../teletext/events` streams the changes and `.../teletext/subtitles/<page>` streams the subtitles of a page.
    /// @param server The server of the native interface.
    void mount(httplib::Server& server, const BearerToken&) override;

    /// @inheritdoc
    [[nodiscard]] std::optional<std::string_view> log_route(const httplib::Request& request) const override;

    /// @brief Gets how many event and subtitle streams are open.
    /// @return The count.
    [[nodiscard]] std::size_t streams_open() const noexcept { return streams_.taken(); }

    /// @brief Gets how many requests are waiting for a page.
    /// @return The count.
    [[nodiscard]] std::size_t waits_open() const noexcept { return waits_.taken(); }

private:
    /// @brief A member that answers a route.
    using Handler = void (TeletextRoutes::*)(const httplib::Request&, httplib::Response&) const;
    /// @brief Makes the feed of a stream over a cache.
    using FeedFactory = std::function<std::unique_ptr<TeletextFeed>(const application::teletext::TeletextPageCache&)>;

    /// @brief One route: where it is mounted, how the log names it and who answers it.
    struct Route {
        /// @brief Makes a route.
        /// @param pattern_text The pattern the server mounts.
        /// @param logged_name How the log names the route.
        /// @param answer The member that answers it.
        Route(std::string pattern_text, std::string_view logged_name, Handler answer)
            : pattern(std::move(pattern_text)), logged(logged_name), handler(answer), matcher(pattern)
        {
        }

        /// @brief The pattern the server mounts.
        std::string pattern;
        /// @brief How the log names the route.
        std::string_view logged;
        /// @brief The member that answers it.
        Handler handler;
        /// @brief Matches the path of the route.
        std::regex matcher;
    };

    /// @brief What a request that gets as far as the cache holds: the session and the wait it asked for.
    struct Admitted {
        /// @brief The share of the session of the channel.
        application::teletext::TeletextLease lease;
        /// @brief The wait the request asked for.
        PageWait wait;
    };

    /// @brief Reads the channel of a request and checks that it can have teletext, writing the refusal when it cannot.
    /// @param request The request.
    /// @param response The answer, which receives the refusal.
    /// @return The number, or nothing.
    [[nodiscard]] std::optional<std::uint32_t> channel_of(const httplib::Request& request, httplib::Response& response) const;

    /// @brief Takes a share of the session of a channel, writing the refusal when there is none.
    /// @param channel The channel.
    /// @param response The answer, which receives the refusal.
    /// @return The share, or nothing.
    [[nodiscard]] std::optional<application::teletext::TeletextLease> open_channel(std::uint32_t channel, httplib::Response& response) const;

    /// @brief Admits a request: reads its channel and its wait and takes the share of the session.
    /// @param request The request.
    /// @param response The answer, which receives the refusal.
    /// @return The share with the wait, or nothing.
    [[nodiscard]] std::optional<Admitted> admit(const httplib::Request& request, httplib::Response& response) const;

    /// @brief Serves the list of the pages held.
    /// @param request The request.
    /// @param response The answer.
    void list(const httplib::Request& request, httplib::Response& response) const;

    /// @brief Serves one page.
    /// @param request The request.
    /// @param response The answer.
    void page(const httplib::Request& request, httplib::Response& response) const;

    /// @brief Answers that a page is not there, and writes it at Debug without the page or the channel.
    /// @param response The answer.
    void page_unknown(httplib::Response& response) const;
    /// @brief Serves the stream of the changes of the pages.
    /// @param request The request.
    /// @param response The answer.
    void events(const httplib::Request& request, httplib::Response& response) const;

    /// @brief Serves the stream of the subtitles of a page.
    /// @param request The request.
    /// @param response The answer.
    void subtitles(const httplib::Request& request, httplib::Response& response) const;

    /// @brief Opens a stream over the cache of a channel.
    /// @param request The request.
    /// @param response The answer.
    /// @param make_feed Makes the feed of the stream.
    void open_stream(const httplib::Request& request, httplib::Response& response, const FeedFactory& make_feed) const;

    /// @brief Writes the stream of a feed until the client leaves or the feed ends.
    /// @param response The answer.
    /// @param lease The share of the session, kept while the stream is open.
    /// @param seat The seat of the stream.
    /// @param feed The feed that writes the events.
    void stream(httplib::Response& response, application::teletext::TeletextLease lease, SeatLimit::Seat seat,
        std::unique_ptr<TeletextFeed> feed) const;

    /// @brief Takes the lines of the routes.
    std::shared_ptr<application::Diagnostics> diagnostics_;
    /// @brief The table of sessions.
    application::teletext::TeletextSessions& sessions_;
    /// @brief The times and limits of the routes.
    TeletextRouteTimes times_;
    /// @brief Limits the streams open.
    mutable SeatLimit streams_;
    /// @brief Limits the requests that wait for a page.
    mutable SeatLimit waits_;
    /// @brief Keeps the documents of the pages written last.
    TeletextRenderedPages rendered_;
    /// @brief The routes of the group.
    std::vector<Route> routes_;
};

} // namespace qvn::delivery