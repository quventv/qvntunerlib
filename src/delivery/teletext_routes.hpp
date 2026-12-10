#pragma once

#include <chrono>
#include <memory>
#include <optional>
#include <regex>
#include <string>
#include <string_view>

#include <spdlog/spdlog.h>

#include "application/teletext/teletext_sessions.hpp"
#include "delivery/diagnostic_channel.hpp"
#include "delivery/route_group.hpp"
#include "delivery/seat_limit.hpp"
#include "delivery/teletext_documents.hpp"
#include "delivery/teletext_feeds.hpp"

namespace qvn::delivery {

/// @brief Holds the times of the teletext routes.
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

/// @brief Serves the teletext of the channels of the line-up.
/// @details Every route asks the table of sessions for the session of the channel, which opens the channel as one more
/// viewer of its multiplex on the first request and shares it afterwards. The routes only read, so they ask for no token.
/// An event stream holds one worker of the frontend for as long as it is open, and a request that waits holds one for the
/// wait; both are limited, and a request past the limit is refused with 503 `teletext.busy`.
class TeletextRoutes final : public RouteGroup {
public:
    /// @brief Makes the group.
    /// @param sessions The table of sessions; it must outlive the group.
    /// @param logger The logger of the host.
    /// @param times The times of the routes.
    /// @exception std::invalid_argument The logger is null.
    TeletextRoutes(application::teletext::TeletextSessions& sessions, std::shared_ptr<spdlog::logger> logger, TeletextRouteTimes times = {});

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
    [[nodiscard]] std::optional<std::uint32_t> channel_of(const httplib::Request& request, httplib::Response& response) const;
    [[nodiscard]] std::optional<application::teletext::TeletextLease> open_channel(std::uint32_t channel, httplib::Response& response) const;
    [[nodiscard]] std::chrono::milliseconds wait_of(const httplib::Request& request) const;
    [[nodiscard]] std::optional<application::teletext::TeletextPage> wait_for_page(const application::teletext::TeletextPageCache& cache,
        const application::teletext::TeletextPageKey& wanted, bool exact, std::chrono::milliseconds wait) const;
    void list(const httplib::Request& request, httplib::Response& response) const;
    void page(const httplib::Request& request, httplib::Response& response) const;
    void events(const httplib::Request& request, httplib::Response& response) const;
    void subtitles(const httplib::Request& request, httplib::Response& response) const;
    void stream(httplib::Response& response, application::teletext::TeletextLease lease, SeatLimit::Seat seat,
        std::unique_ptr<TeletextFeed> feed) const;
    application::teletext::TeletextSessions& sessions_;
    std::shared_ptr<spdlog::logger> logger_;
    TeletextRouteTimes times_;
    DiagnosticChannel diagnostic_;
    mutable SeatLimit streams_;
    mutable SeatLimit waits_;
    std::string list_text_;
    std::string page_text_;
    std::string events_text_;
    std::string subtitles_text_;
    std::regex list_path_;
    std::regex page_path_;
    std::regex events_path_;
    std::regex subtitles_path_;
};

} // namespace qvn::delivery