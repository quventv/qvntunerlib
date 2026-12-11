#pragma once

#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "application/diagnostics.hpp"
#include "delivery/route_group.hpp"
#include "qvntuner/events.hpp"
#include "session/event_policy.hpp"

namespace qvn::server {

/// @brief Hands the events of a subscription to the thread of a request one at a time.
/// @details The dispatcher calls `deliver` from its own thread and the request thread calls `take`. `deliver` waits while the last event
/// is not taken, so a client that reads slowly holds back its own subscription, whose queue keeps what waits and tells how much it lost.
class EventHandoff final : public qvntuner::EventSink {
public:
    /// @inheritdoc
    void deliver(const qvntuner::Event& event) noexcept override;

    /// @brief Takes the event that was handed over, waiting for one.
    /// @param wait The longest wait.
    /// @return The event, or nothing when none came in time or the handoff was closed.
    [[nodiscard]] std::optional<qvntuner::Event> take(std::chrono::milliseconds wait);

    /// @brief Ends the handoff: a waiting `deliver` returns and none after it keeps anything.
    void close() noexcept;

    /// @brief Tells whether the handoff was closed.
    /// @return True when it was.
    [[nodiscard]] bool closed() const noexcept;

private:
    mutable std::mutex mutex_;
    std::condition_variable ready_;
    std::condition_variable space_;
    std::optional<qvntuner::Event> slot_;
    bool closed_ = false;
};

/// @brief Serves the events of a session as server-sent events: `GET /api/v1/events`.
/// @details The route asks for the token, since the events of the tuners and of the leases say who watches or records what. It
/// is checked before the kinds. Each stream holds one worker of the frontend, so at most `most_streams` are served at once.
class EventRoutes final : public delivery::RouteGroup {
public:
    /// @brief The most streams served at once.
    static constexpr unsigned most_streams = 8;
    /// @brief The silence after which a comment line keeps the connection open.
    static constexpr std::chrono::seconds keep_alive{15};

    /// @brief Makes the group.
    /// @param bus The bus of the events of the session; it must outlive the group.
    /// @param diagnostics The port the refusals are written to; not null.
    /// @param most The most streams served at once; each holds a worker of the frontend, so the frontend needs more workers than this.
    EventRoutes(session::SessionEventBus& bus, std::shared_ptr<application::Diagnostics> diagnostics, unsigned most = most_streams);

    /// @brief Mounts `GET /api/v1/events` with an optional `kinds` list of the kinds to receive.
    /// @param server The server of the native interface.
    /// @param token The secret the route asks for; 401 `token.invalid` without it, 403 `events.disabled` when the host set none.
    void mount(httplib::Server& server, const delivery::BearerToken& token) override;

    /// @inheritdoc
    [[nodiscard]] std::optional<std::string_view> log_route(const httplib::Request& request) const override;

    /// @brief Ends every stream that is open, which the server does before it stops its frontend, so that no request holds a worker
    /// until the next comment line.
    void close() noexcept;

    /// @brief Writes an event as the frame of a server-sent event.
    /// @param event The event.
    /// @return The frame: the name of the event, its number and its JSON data.
    [[nodiscard]] static std::string frame_of(const qvntuner::Event& event);

private:
    void serve(const httplib::Request& request, httplib::Response& response, const delivery::BearerToken& token);
    /// @brief Takes one of the places for streams and records the handoff, or writes the refusal.
    [[nodiscard]] std::shared_ptr<EventHandoff> reserve(httplib::Response& response);
    /// @brief Gives the response the chunked content that writes the frames of one stream.
    void stream(httplib::Response& response, std::shared_ptr<EventHandoff> handoff, std::shared_ptr<application::Subscribed> subscription);

    session::SessionEventBus& bus_;
    std::shared_ptr<application::Diagnostics> diagnostics_;
    unsigned most_;
    std::atomic<unsigned> open_{0};
    std::mutex streams_mutex_;
    std::vector<std::weak_ptr<EventHandoff>> streams_;
    bool closed_ = false;
};

} // namespace qvn::server
