#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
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
    /// @brief Guards the slot and the flag.
    mutable std::mutex mutex_;
    /// @brief Signalled when an event is in the slot.
    std::condition_variable ready_;
    /// @brief Signalled when the slot is free.
    std::condition_variable space_;
    /// @brief The event handed over and not yet taken.
    std::optional<qvntuner::Event> slot_;
    /// @brief Whether the handoff was closed.
    bool closed_ = false;
};

/// @brief Serves the events of a session as server-sent events: `GET /api/v1/events`.
/// @details The route asks for the token, since the events of the tuners and of the leases say who watches or records what. It
/// is checked before the kinds. Each stream holds one worker of the frontend, so at most `most_streams` are served at once.
class EventRoutes final : public delivery::RouteGroup {
public:
    /// @brief The most streams served at once.
    static constexpr unsigned most_streams = 8;
    /// @brief The silence after which a comment line keeps the connection open, unless the group is made with another.
    static constexpr std::chrono::milliseconds default_keep_alive{15000};

    /// @brief Makes the group.
    /// @param bus The bus of the events of the session; it must outlive the group.
    /// @param diagnostics The port the refusals are written to; not null.
    /// @param most The most streams served at once; each holds a worker of the frontend, so the frontend needs more workers than this.
    /// @param keep_alive The silence after which a comment line keeps the connection open; a test shortens it.
    EventRoutes(session::SessionEventBus& bus, std::shared_ptr<application::Diagnostics> diagnostics, unsigned most = most_streams,
        std::chrono::milliseconds keep_alive = default_keep_alive);

    /// @brief Mounts `GET /api/v1/events` with an optional `kinds` list of the kinds to receive.
    /// @param server The server of the native interface.
    /// @param token The secret the route asks for; 401 `token.invalid` without it, 403 `events.disabled` when the host set none. The group
    /// keeps a reference to it, so it must outlive the group, as the frontend that mounts the group does.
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
    /// @brief Holds one of the places for streams and gives it back when it goes out of scope or when it is told to.
    class StreamSlot final {
    public:
        /// @brief Holds a place already counted.
        /// @param open The count of the places held.
        explicit StreamSlot(std::atomic<unsigned>& open) noexcept : open_(&open) {}

        /// @brief Takes the place of another slot.
        /// @param other The slot, which holds none afterwards.
        StreamSlot(StreamSlot&& other) noexcept : open_(std::exchange(other.open_, nullptr)) {}
        StreamSlot(const StreamSlot&) = delete;
        StreamSlot& operator=(const StreamSlot&) = delete;
        StreamSlot& operator=(StreamSlot&&) = delete;
        /// @brief Gives the place back.
        ~StreamSlot() { release(); }

        /// @brief Gives the place back; a second call does nothing.
        void release() noexcept
        {
            if (auto* open = std::exchange(open_, nullptr)) { open->fetch_sub(1); }
        }

    private:
        /// @brief The count of the places held, or null once given back.
        std::atomic<unsigned>* open_;
    };

    /// @brief A place for a stream and the handoff that serves it.
    struct Reservation {
        /// @brief Hands the events to the request.
        std::shared_ptr<EventHandoff> handoff;
        /// @brief The place the stream holds.
        StreamSlot slot;
    };

    /// @brief Serves a request for the events.
    /// @param request The request.
    /// @param response The answer.
    /// @param token The secret the route asks for.
    void serve(const httplib::Request& request, httplib::Response& response, const delivery::BearerToken& token);

    /// @brief Takes one of the places for streams and records the handoff, or writes the refusal.
    /// @param response The answer, which takes the refusal.
    /// @return The reservation, or nothing when none was made.
    [[nodiscard]] std::optional<Reservation> reserve(httplib::Response& response);
    /// @brief Gives the response the chunked content that writes the frames of one stream.
    /// @param response The answer.
    /// @param reservation The place and the handoff of the stream.
    /// @param subscription The subscription of the stream, which the end of the stream cancels.
    void stream(httplib::Response& response, Reservation reservation, std::shared_ptr<application::Subscribed> subscription);

    /// @brief The bus of the events of the session.
    session::SessionEventBus& bus_;
    /// @brief Takes the lines of the route.
    std::shared_ptr<application::Diagnostics> diagnostics_;
    /// @brief The most streams served at once.
    unsigned most_;
    /// @brief The silence after which a comment line is written.
    std::chrono::milliseconds keep_alive_;
    /// @brief The places held by the streams.
    std::atomic<unsigned> open_{0};
    /// @brief Guards the streams and the flag.
    std::mutex streams_mutex_;
    /// @brief The handoffs of the streams open.
    std::vector<std::weak_ptr<EventHandoff>> streams_;
    /// @brief Whether the group was closed.
    bool closed_ = false;
};

} // namespace qvn::server
