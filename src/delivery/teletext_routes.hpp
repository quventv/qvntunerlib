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
    std::chrono::milliseconds duration_;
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
    using Handler = void (TeletextRoutes::*)(const httplib::Request&, httplib::Response&) const;
    using FeedFactory = std::function<std::unique_ptr<TeletextFeed>(const application::teletext::TeletextPageCache&)>;

    /// @brief One route: where it is mounted, how the log names it and who answers it.
    struct Route {
        Route(std::string pattern_text, std::string_view logged_name, Handler answer)
            : pattern(std::move(pattern_text)), logged(logged_name), handler(answer), matcher(pattern)
        {
        }

        std::string pattern;
        std::string_view logged;
        Handler handler;
        std::regex matcher;
    };

    /// @brief Says which transmission of a page a request asks for.
    enum class PageMatch {
        /// @brief The transmission with the sub-code the path names.
        exact,
        /// @brief The latest transmission of the page, whatever its sub-code.
        latest,
    };

    /// @brief What a request that gets as far as the cache holds: the session and the wait it asked for.
    struct Admitted {
        application::teletext::TeletextLease lease;
        PageWait wait;
    };

    [[nodiscard]] std::optional<std::uint32_t> channel_of(const httplib::Request& request, httplib::Response& response) const;
    [[nodiscard]] std::optional<application::teletext::TeletextLease> open_channel(std::uint32_t channel, httplib::Response& response) const;
    [[nodiscard]] std::optional<Admitted> admit(const httplib::Request& request, httplib::Response& response) const;
    [[nodiscard]] std::optional<application::teletext::TeletextPage> wait_for_page(const application::teletext::TeletextPageCache& cache,
        const application::teletext::TeletextPageKey& wanted, PageMatch match, std::chrono::milliseconds wait) const;
    void list(const httplib::Request& request, httplib::Response& response) const;
    void page(const httplib::Request& request, httplib::Response& response) const;
    void events(const httplib::Request& request, httplib::Response& response) const;
    void subtitles(const httplib::Request& request, httplib::Response& response) const;
    void open_stream(const httplib::Request& request, httplib::Response& response, const FeedFactory& make_feed) const;
    void stream(httplib::Response& response, application::teletext::TeletextLease lease, SeatLimit::Seat seat,
        std::unique_ptr<TeletextFeed> feed) const;

    std::shared_ptr<application::Diagnostics> diagnostics_;
    application::teletext::TeletextSessions& sessions_;
    TeletextRouteTimes times_;
    mutable SeatLimit streams_;
    mutable SeatLimit waits_;
    TeletextRenderedPages rendered_;
    std::vector<Route> routes_;
};

} // namespace qvn::delivery