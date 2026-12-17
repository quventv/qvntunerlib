#include "server/event_routes.hpp"

#include <chrono>
#include <concepts>
#include <format>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "application/handled_exception.hpp"
#include "delivery/json_reply.hpp"
#include "delivery/native_api_frontend.hpp"
#include "delivery/server_sent_events.hpp"
#include "domain/contract.hpp"

namespace qvn::server {

namespace {

/// @brief The path of the route.
constexpr std::string_view events_path = "/api/v1/events";

using qvntuner::EventKind;

/// @brief Gets the name of the outcome of a scan in a frame.
/// @param outcome The outcome.
/// @return The name.
[[nodiscard]] constexpr std::string_view scan_outcome(qvntuner::ScanOutcome outcome) noexcept
{
    switch (outcome) {
    case qvntuner::ScanOutcome::none: return "none";
    case qvntuner::ScanOutcome::completed: return "completed";
    case qvntuner::ScanOutcome::interrupted: return "interrupted";
    case qvntuner::ScanOutcome::nothing_found: return "nothing_found";
    }
    return "unknown";
}

/// @brief Gets the name of the origin of a line-up in a frame.
/// @param origin The origin.
/// @return The name.
[[nodiscard]] constexpr std::string_view lineup_origin(qvntuner::LineupOrigin origin) noexcept
{
    switch (origin) {
    case qvntuner::LineupOrigin::empty: return "empty";
    case qvntuner::LineupOrigin::restored: return "restored";
    case qvntuner::LineupOrigin::scanned: return "scanned";
    }
    return "unknown";
}

/// @brief Gets the name of a change of a device in a frame.
/// @param change The change.
/// @return The name.
[[nodiscard]] constexpr std::string_view device_change(qvntuner::DeviceChange change) noexcept
{
    switch (change) {
    case qvntuner::DeviceChange::added: return "added";
    case qvntuner::DeviceChange::state: return "state";
    case qvntuner::DeviceChange::removed: return "removed";
    }
    return "unknown";
}

/// @brief Gets the name of a change of the guide in a frame.
/// @param change The change.
/// @return The name.
[[nodiscard]] constexpr std::string_view guide_change(qvntuner::GuideChange change) noexcept
{
    switch (change) {
    case qvntuner::GuideChange::updated: return "updated";
    case qvntuner::GuideChange::refresh_finished: return "refresh_finished";
    }
    return "unknown";
}

/// @brief Gets the name of a change of a lease in a frame.
/// @param change The change.
/// @return The name.
[[nodiscard]] constexpr std::string_view lease_change(qvntuner::LeaseChange change) noexcept
{
    switch (change) {
    case qvntuner::LeaseChange::taken: return "taken";
    case qvntuner::LeaseChange::released: return "released";
    case qvntuner::LeaseChange::expired: return "expired";
    }
    return "unknown";
}

/// @brief The name and the data of a frame.
struct Rendered {
    /// @brief The name of the event.
    std::string_view name;
    /// @brief The data, in JSON.
    std::string data;
};

/// @brief Writes the name and the data of one alternative of an event; each has a branch of its own.
/// @tparam Body The alternative.
/// @param body The body of the event.
/// @return The name and the data.
template <class Body>
[[nodiscard]] Rendered render(const Body& body)
{
    if constexpr (std::same_as<Body, qvntuner::ScanEvent>) {
        return {"scan", std::format(R"({{"finished":{},"asked":{},"total":{},"services":{},"outcome":"{}"}})", body.finished, body.asked, body.total,
                            body.services, scan_outcome(body.outcome))};
    } else if constexpr (std::same_as<Body, qvntuner::LineupEvent>) {
        return {"lineup", std::format(R"({{"origin":"{}","channels":{}}})", lineup_origin(body.origin), body.channels)};
    } else if constexpr (std::same_as<Body, qvntuner::DeviceEvent>) {
        return {"device", std::format(R"({{"change":"{}","ordinal":{},"state":"{}"}})", device_change(body.change), body.ordinal, code_of(body.state))};
    } else if constexpr (std::same_as<Body, qvntuner::GuideUpdateEvent>) {
        return {"guide", std::format(R"({{"change":"{}","events":{},"outcome":"{}"}})", guide_change(body.change), body.events, code_of(body.outcome))};
    } else if constexpr (std::same_as<Body, qvntuner::LeaseEvent>) {
        return {"lease", std::format(R"({{"change":"{}","channel":{},"tuner":{}}})", lease_change(body.change), body.channel, body.tuner)};
    } else if constexpr (std::same_as<Body, qvntuner::TunerEvent>) {
        return {"tuner", std::format(R"({{"index":{},"state":"{}","channel":{}}})", body.index, code_of(body.use),
                             body.channel ? std::to_string(*body.channel) : std::string("null"))};
    } else if constexpr (std::same_as<Body, qvntuner::LaggedEvent>) {
        return {"lagged", std::format(R"({{"missed":{}}})", body.missed)};
    } else if constexpr (std::same_as<Body, qvntuner::EndedEvent>) {
        return {"ended", std::string(R"({"reason":"session_closed"})")};
    } else {
        static_assert(sizeof(Body) == 0, "An alternative of EventBody has no frame.");
    }
}

/// @brief Reads the kinds a request asks for.
/// @param request The request.
/// @return The kinds, all of them when the parameter is absent, or nothing when it is repeated or names a kind this version does not know.
[[nodiscard]] std::optional<std::vector<EventKind>> kinds_of(const httplib::Request& request)
{
    std::vector<EventKind> kinds;
    if (!request.has_param("kinds")) {
        for (std::size_t index = 0; index < qvntuner::event_kind_count; ++index) { kinds.push_back(static_cast<EventKind>(index)); }
        return kinds;
    }
    // A repeated parameter names two lists.
    if (request.get_param_value_count("kinds") != 1) { return std::nullopt; }
    const std::string list = request.get_param_value("kinds");
    std::size_t from = 0;
    while (from <= list.size()) {
        const auto comma = list.find(',', from);
        const std::string_view word = std::string_view(list).substr(from, comma == std::string::npos ? std::string::npos : comma - from);
        std::optional<EventKind> found;
        for (std::size_t index = 0; index < qvntuner::event_kind_count; ++index) {
            if (qvntuner::code_of(static_cast<EventKind>(index)) == word) { found = static_cast<EventKind>(index); }
        }
        if (!found) { return std::nullopt; }
        kinds.push_back(*found);
        if (comma == std::string::npos) { break; }
        from = comma + 1;
    }
    return kinds;
}

} // namespace

void EventHandoff::deliver(const qvntuner::Event& event) noexcept
{
    std::unique_lock lock(mutex_);
    space_.wait(lock, [this] { return !slot_.has_value() || closed_; });
    if (closed_) { return; }
    slot_ = event;
    ready_.notify_one();
}

std::optional<qvntuner::Event> EventHandoff::take(std::chrono::milliseconds wait)
{
    std::unique_lock lock(mutex_);
    ready_.wait_for(lock, wait, [this] { return slot_.has_value() || closed_; });
    if (!slot_) { return std::nullopt; }
    auto event = std::move(*slot_);
    slot_.reset();
    space_.notify_one();
    return event;
}

void EventHandoff::close() noexcept
{
    const std::scoped_lock lock(mutex_);
    closed_ = true;
    slot_.reset();
    space_.notify_all();
    ready_.notify_all();
}

bool EventHandoff::closed() const noexcept
{
    const std::scoped_lock lock(mutex_);
    return closed_;
}

void EventRoutes::close() noexcept
{
    std::vector<std::shared_ptr<EventHandoff>> open;
    {
        const std::scoped_lock lock(streams_mutex_);
        closed_ = true;
        for (const auto& stream : streams_) {
            if (auto handoff = stream.lock()) { open.push_back(std::move(handoff)); }
        }
        streams_.clear();
    }
    for (const auto& handoff : open) { handoff->close(); }
}

EventRoutes::EventRoutes(session::SessionEventBus& bus, std::shared_ptr<application::Diagnostics> diagnostics, unsigned most,
    std::chrono::milliseconds keep_alive)
    : bus_(bus), diagnostics_(std::move(diagnostics)), most_(most), keep_alive_(keep_alive)
{
    QVN_EXPECTS(diagnostics_ != nullptr);
    QVN_EXPECTS(keep_alive_ > std::chrono::milliseconds::zero());
}

void EventRoutes::mount(httplib::Server& server, const delivery::BearerToken& token)
{
    server.Get(std::string(events_path), [this, &token](const httplib::Request& request, httplib::Response& response) { serve(request, response, token); });
}

std::optional<std::string_view> EventRoutes::log_route(const httplib::Request& request) const
{
    return request.path == events_path ? std::optional<std::string_view>(events_path) : std::nullopt;
}

std::string EventRoutes::frame_of(const qvntuner::Event& event)
{
    const auto rendered = std::visit([](const auto& body) { return render(body); }, event.body);
    return std::format("event: {}\nid: {}\ndata: {}\n\n", rendered.name, event.sequence, rendered.data);
}

std::optional<EventRoutes::Reservation> EventRoutes::reserve(httplib::Response& response)
{
    if (open_.fetch_add(1) >= most_) {
        open_.fetch_sub(1);
        diagnostics_->info("events.stream_refused", "A stream of events was refused: {} are open.", most_);
        delivery::JsonReply(response).refuse(httplib::StatusCode::ServiceUnavailable_503, "events.busy");
        return std::nullopt;
    }
    // From here the place goes back by itself, whatever throws.
    StreamSlot slot(open_);
    auto handoff = std::make_shared<EventHandoff>();
    const std::scoped_lock lock(streams_mutex_);
    if (closed_) {
        delivery::JsonReply(response).refuse(httplib::StatusCode::ServiceUnavailable_503, "events.busy");
        return std::nullopt;
    }
    std::erase_if(streams_, [](const std::weak_ptr<EventHandoff>& held) { return held.expired(); });
    streams_.push_back(handoff);
    return Reservation{std::move(handoff), std::move(slot)};
}

void EventRoutes::serve(const httplib::Request& request, httplib::Response& response, const delivery::BearerToken& token)
{
    if (!delivery::TokenGate(token).admits(request, response, "events.disabled")) {
        diagnostics_->warning("events.unauthorized", "A request for the events without the token was refused.");
        return;
    }
    const auto asked = kinds_of(request);
    if (!asked) {
        diagnostics_->debug("events.invalid", "A request for the events named a kind this version does not know.");
        delivery::JsonReply(response).refuse(httplib::StatusCode::BadRequest_400, "events.invalid");
        return;
    }
    auto reservation = reserve(response);
    if (!reservation) { return; }
    qvntuner::EventKinds kinds;
    for (const EventKind kind : *asked) { kinds = kinds.with(kind); }
    auto made = bus_.subscribe(reservation->handoff, [kinds](const qvntuner::Event& event) {
        const auto kind = qvntuner::kind_of(event.body);
        return !kind || kinds.contains(*kind);
    });
    if (!made) {
        // Only a full bus is a limit met.
        std::string_view code = "events.busy";
        switch (made.error()) {
        case application::SubscribeRefusal::full:
            diagnostics_->info("events.stream_refused", "A stream of events was refused: the session serves the most subscriptions.");
            break;
        case application::SubscribeRefusal::closed:
            diagnostics_->debug("events.stream_closed_bus", "A stream of events was refused: the bus of the session is closed.");
            break;
        case application::SubscribeRefusal::unavailable:
            diagnostics_->debug("events.stream_no_thread", "A stream of events was refused: the thread of its subscription was not made.");
            code = "tuner.failed";
            break;
        }
        delivery::JsonReply(response).refuse(httplib::StatusCode::ServiceUnavailable_503, code);
        return;
    }
    diagnostics_->info("events.stream_opened", "A stream of events was opened for {} kind(s).", asked->size());
    stream(response, std::move(*reservation), *made);
}

void EventRoutes::stream(httplib::Response& response, Reservation reservation, std::shared_ptr<application::Subscribed> subscription)
{
    struct Stream {
        std::shared_ptr<EventHandoff> handoff;
        std::shared_ptr<application::Subscribed> subscription;
        StreamSlot slot;
        bool opened = false;
        bool finished = false;
    };
    auto stream = std::make_shared<Stream>(Stream{std::move(reservation.handoff), std::move(subscription), std::move(reservation.slot)});
    response.set_header("Cache-Control", "no-store");
    response.set_chunked_content_provider(
        "text/event-stream",
        [this, stream](std::size_t, httplib::DataSink& sink) {
            try {
                std::string chunk;
                if (!stream->opened) {
                    stream->opened = true;
                    chunk = std::format("event: open\ndata: {{\"api\":{}}}\n\n", delivery::NativeApiFrontend::version);
                } else if (const auto event = stream->handoff->take(keep_alive_)) {
                    chunk = frame_of(*event);
                    stream->finished = std::holds_alternative<qvntuner::EndedEvent>(event->body);
                } else if (stream->handoff->closed()) {
                    return false;
                } else {
                    chunk = delivery::ServerSentEvents().keep_alive();
                }
                if (!sink.write(chunk.data(), chunk.size())) { return false; }
                if (stream->finished) { sink.done(); }
                return true;
            } catch (...) {
                diagnostics_->warning("events.stream_fault", "A stream of events ended on a fault: {}.", application::HandledException().text());
                return false;
            }
        },
        [this, stream](bool completed) {
            stream->handoff->close();
            stream->subscription->cancel();
            stream->slot.release();
            diagnostics_->debug("events.stream_closed", "A stream of events was closed, {}.", completed ? "ended" : "cut off");
        });
}

} // namespace qvn::server
