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
#include "delivery/teletext_documents.hpp"

namespace qvn::delivery {

/// @brief Holds the times of the teletext routes.
struct TeletextRouteTimes {
    /// @brief The longest a request may ask to wait for a page, with `wait`.
    std::chrono::milliseconds longest_wait{10'000};
    /// @brief How often an idle event stream sends a comment, so a closed connection is noticed.
    std::chrono::milliseconds keep_alive{15'000};
};

/// @brief Serves the teletext of the channels of the line-up.
/// @details Every route asks the table of sessions for the session of the channel, which opens the channel as one more
/// viewer of its multiplex on the first request and shares it afterwards. The routes only read, so they ask for no token.
/// An event stream holds one worker of the frontend for as long as it is open.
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

private:
    [[nodiscard]] std::optional<application::teletext::TeletextLease> open_channel(const httplib::Request& request, httplib::Response& response) const;
    [[nodiscard]] std::chrono::milliseconds wait_of(const httplib::Request& request) const;
    void list(const httplib::Request& request, httplib::Response& response) const;
    void page(const httplib::Request& request, httplib::Response& response) const;
    void events(const httplib::Request& request, httplib::Response& response) const;
    void subtitles(const httplib::Request& request, httplib::Response& response) const;

    application::teletext::TeletextSessions& sessions_;
    std::shared_ptr<spdlog::logger> logger_;
    TeletextRouteTimes times_;
    DiagnosticChannel diagnostic_;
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