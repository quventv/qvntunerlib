#pragma once

/// @file
/// @brief Defines the events a session reports, the sink that receives them and the subscription that connects the two.

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>

#include "qvntuner/devices.hpp"
#include "qvntuner/export.hpp"
#include "qvntuner/guide.hpp"
#include "qvntuner/tuners.hpp"
#include "qvntuner/types.hpp"

namespace qvntuner {

/// @brief Names a kind of event.
enum class EventKind : std::uint8_t {
    /// @brief The progress or the end of a scan.
    scan,
    /// @brief A change of the line-up.
    lineup,
    /// @brief A device added, removed or changed state.
    device,
    /// @brief The guide updated, or a refresh of it finished.
    guide,
    /// @brief A recording lease taken, released or expired.
    lease,
    /// @brief A change of what holds a tuner.
    tuner,
};

/// @brief Gets the code of a kind in the documents of the HTTP interface: the name of its event and the word of `?kinds=`.
/// @param kind The kind.
/// @return The code, with static storage; `unknown` for a value this version does not name.
[[nodiscard]] constexpr std::string_view code_of(EventKind kind) noexcept
{
    switch (kind) {
    case EventKind::scan: return "scan";
    case EventKind::lineup: return "lineup";
    case EventKind::device: return "device";
    case EventKind::guide: return "guide";
    case EventKind::lease: return "lease";
    case EventKind::tuner: return "tuner";
    }
    return "unknown";
}

/// @brief The number of kinds of event: the enumerators from zero up to the first value `code_of` does not name.
/// @details It is derived from `code_of`, whose `switch` has no default label, so a kind added to the enumeration is told by the
/// compiler until it has a code, and counted from then on; `all` and every check over the kinds follow it.
inline constexpr std::size_t event_kind_count = [] {
    std::size_t count = 0;
    while (code_of(static_cast<EventKind>(count)) != "unknown") { ++count; }
    return count;
}();

/// @brief Selects the kinds of event a subscription receives.
/// @details `LaggedEvent` and `EndedEvent` are no kind: they are delivered whatever the selection, since they say that others were
/// lost or that none follows.
class EventKinds {
public:
    /// @brief Selects nothing.
    constexpr EventKinds() noexcept = default;

    /// @brief Selects the kinds listed.
    /// @param kinds The kinds, repeats allowed.
    constexpr EventKinds(std::initializer_list<EventKind> kinds) noexcept
    {
        for (const EventKind kind : kinds) { bits_ |= bit_of(kind); }
    }

    /// @brief Selects every kind this version names, as `event_kind_count` counts them.
    /// @return The selection.
    [[nodiscard]] static constexpr EventKinds all() noexcept
    {
        EventKinds kinds;
        for (std::size_t index = 0; index < event_kind_count; ++index) { kinds.bits_ |= bit_of(static_cast<EventKind>(index)); }
        return kinds;
    }

    /// @brief Makes the selection that holds this one and a kind more.
    /// @param kind The kind to add.
    /// @return The selection.
    [[nodiscard]] constexpr EventKinds with(EventKind kind) const noexcept
    {
        EventKinds more = *this;
        more.bits_ |= bit_of(kind);
        return more;
    }

    /// @brief Tells whether a kind is selected.
    /// @param kind The kind.
    /// @return True when it is.
    [[nodiscard]] constexpr bool contains(EventKind kind) const noexcept { return (bits_ & bit_of(kind)) != 0; }

    /// @brief Tells whether nothing is selected.
    /// @return True when no kind is.
    [[nodiscard]] constexpr bool empty() const noexcept { return bits_ == 0; }

    /// @brief Compares two selections.
    /// @param left The first selection.
    /// @param right The second selection.
    /// @return True when the same kinds are selected.
    [[nodiscard]] friend constexpr bool operator==(EventKinds left, EventKinds right) noexcept = default;

private:
    // An unnamed kind selects nothing.
    [[nodiscard]] static constexpr std::uint32_t bit_of(EventKind kind) noexcept
    {
        const auto index = static_cast<std::size_t>(std::to_underlying(kind));
        return index < event_kind_count ? std::uint32_t{1} << index : std::uint32_t{0};
    }

    std::uint32_t bits_ = 0;
};

/// @brief Reports the progress of a scan, or its end.
/// @details A progress event is replaced by a newer one while it waits; the event that ends the scan is never replaced.
struct ScanEvent {
    /// @brief Whether the scan ended. The other fields then hold its last state.
    bool finished = false;
    /// @brief The carrier groups consumed so far.
    std::size_t asked = 0;
    /// @brief The carrier groups the scan has to ask.
    std::size_t total = 0;
    /// @brief The services found so far.
    std::size_t services = 0;
    /// @brief How the scan ended; `ScanOutcome::none` while it runs.
    ScanOutcome outcome = ScanOutcome::none;
};

/// @brief Reports that the line-up changed.
/// @details A change is replaced by a newer one while it waits, since a reader asks for the line-up as it stands.
struct LineupEvent {
    /// @brief How the line-up came to be.
    LineupOrigin origin = LineupOrigin::empty;
    /// @brief The channels the line-up holds.
    std::size_t channels = 0;
};

/// @brief Names what happened to a device.
enum class DeviceChange {
    /// @brief The system lists a device it did not list before.
    added,
    /// @brief The state of the device changed.
    state,
    /// @brief The system no longer lists the device; it stays in the list as `DeviceState::removed`.
    removed,
};

/// @brief Reports a device added, removed or changed.
/// @details A change of state is replaced by a newer one for the same device while it waits; an addition and a removal are not.
struct DeviceEvent {
    /// @brief What happened.
    DeviceChange change = DeviceChange::state;
    /// @brief The position of the device in the list `Session::devices` returns.
    std::size_t ordinal = 0;
    /// @brief The state of the device after the change.
    DeviceState state = DeviceState::ready;
};

/// @brief Names what happened to the guide.
enum class GuideChange {
    /// @brief The guide holds events it did not hold.
    updated,
    /// @brief A refresh of the guide ended.
    refresh_finished,
};

/// @brief Reports that the guide changed.
/// @details An update is replaced by a newer one while it waits; the end of a refresh is not.
struct GuideUpdateEvent {
    /// @brief What happened.
    GuideChange change = GuideChange::updated;
    /// @brief The events the guide holds.
    std::size_t events = 0;
    /// @brief How the refresh ended; `GuideRefreshOutcome::none` for an update.
    GuideRefreshOutcome outcome = GuideRefreshOutcome::none;
};

/// @brief Names what happened to a recording lease.
enum class LeaseChange {
    /// @brief A lease was taken.
    taken,
    /// @brief A lease was released.
    released,
    /// @brief A lease no stream opened was dropped after its time ran out.
    expired,
};

/// @brief Reports a recording lease taken, released or expired. It is never replaced while it waits.
/// @details It names no identifier: the identifier is a capability, and an event is given to whoever listens.
struct LeaseEvent {
    /// @brief What happened.
    LeaseChange change = LeaseChange::taken;
    /// @brief The number of the channel the lease holds.
    std::uint32_t channel = 0;
    /// @brief The zero-based index of the tuner the lease holds.
    std::size_t tuner = 0;
};

/// @brief Reports that what holds a tuner changed.
/// @details It is replaced by a newer one for the same tuner while it waits.
struct TunerEvent {
    /// @brief The zero-based index of the tuner.
    std::size_t index = 0;
    /// @brief What holds the tuner now.
    TunerUse use = TunerUse::free;
    /// @brief The number of the channel the tuner is on, or nothing.
    std::optional<std::uint32_t> channel{};
};

/// @brief Says that events were lost because the sink fell behind.
/// @details The queue of a subscription holds the number of events the session sets, 64 by default. When it is full the queue is
/// emptied and this event is delivered in its place, once; the reader then asks for the state it follows instead of replaying what it missed.
struct LaggedEvent {
    /// @brief The events dropped.
    std::uint64_t missed = 0;
};

/// @brief Names why a subscription ended without being cancelled.
enum class EndReason {
    /// @brief The session was destroyed.
    session_closed,
};

/// @brief Says that no event follows. It is delivered last and once, and never to a subscription that was cancelled.
struct EndedEvent {
    /// @brief Why the subscription ended.
    EndReason reason = EndReason::session_closed;
};

/// @brief What an event reports; the alternatives are closed, so a visitor without a branch for each is told by its compiler.
using EventBody = std::variant<ScanEvent, LineupEvent, DeviceEvent, GuideUpdateEvent, LeaseEvent, TunerEvent, LaggedEvent, EndedEvent>;

/// @brief Names the alternative of `EventBody` that reports a kind of event.
/// @details Every `EventKind` has a specialisation, and a kind without one does not compile where the check below instantiates it.
/// @tparam Kind The kind.
template <EventKind Kind>
struct EventFor;

/// @brief Names `ScanEvent` as the alternative that reports the progress or the end of a scan.
template <>
struct EventFor<EventKind::scan> {
    /// @brief The alternative.
    using type = ScanEvent;
};

/// @brief Names `LineupEvent` as the alternative that reports a change of the line-up.
template <>
struct EventFor<EventKind::lineup> {
    /// @brief The alternative.
    using type = LineupEvent;
};

/// @brief Names `DeviceEvent` as the alternative that reports a device added, removed or changed.
template <>
struct EventFor<EventKind::device> {
    /// @brief The alternative.
    using type = DeviceEvent;
};

/// @brief Names `GuideUpdateEvent` as the alternative that reports a change of the guide.
template <>
struct EventFor<EventKind::guide> {
    /// @brief The alternative.
    using type = GuideUpdateEvent;
};

/// @brief Names `LeaseEvent` as the alternative that reports a recording lease taken, released or expired.
template <>
struct EventFor<EventKind::lease> {
    /// @brief The alternative.
    using type = LeaseEvent;
};

/// @brief Names `TunerEvent` as the alternative that reports a change of what holds a tuner.
template <>
struct EventFor<EventKind::tuner> {
    /// @brief The alternative.
    using type = TunerEvent;
};

/// @brief Gets the kind an event body belongs to.
/// @details The visit has a branch for each alternative and no other: an alternative added to `EventBody` without one does not compile.
/// @param body The body.
/// @return The kind, or nothing for `LaggedEvent` and `EndedEvent`, which belong to none.
[[nodiscard]] constexpr std::optional<EventKind> kind_of(const EventBody& body) noexcept
{
    return std::visit(
        [](const auto& event) -> std::optional<EventKind> {
            using Alternative = std::remove_cvref_t<decltype(event)>;
            if constexpr (std::same_as<Alternative, ScanEvent>) { return EventKind::scan; }
            else if constexpr (std::same_as<Alternative, LineupEvent>) { return EventKind::lineup; }
            else if constexpr (std::same_as<Alternative, DeviceEvent>) { return EventKind::device; }
            else if constexpr (std::same_as<Alternative, GuideUpdateEvent>) { return EventKind::guide; }
            else if constexpr (std::same_as<Alternative, LeaseEvent>) { return EventKind::lease; }
            else if constexpr (std::same_as<Alternative, TunerEvent>) { return EventKind::tuner; }
            else if constexpr (std::same_as<Alternative, LaggedEvent> || std::same_as<Alternative, EndedEvent>) { return std::nullopt; }
            else { static_assert(sizeof(Alternative) == 0, "An alternative of EventBody has no kind and is not one of the two that have none."); }
        },
        body);
}

namespace detail {

/// @brief Tells whether every kind of event has the alternative of `EventFor` and `kind_of` gives that alternative back its kind.
/// @tparam Indices The values of the kinds, from zero.
/// @return True when each does.
template <std::size_t... Indices>
[[nodiscard]] constexpr bool every_kind_has_its_alternative(std::index_sequence<Indices...>) noexcept
{
    return ((kind_of(EventBody{typename EventFor<static_cast<EventKind>(Indices)>::type{}}) == static_cast<EventKind>(Indices)) && ...);
}

} // namespace detail

static_assert(detail::every_kind_has_its_alternative(std::make_index_sequence<event_kind_count>{}),
    "Every EventKind names an alternative of EventBody that reports it.");
static_assert(std::variant_size_v<EventBody> == event_kind_count + 2,
    "EventBody holds one alternative for each EventKind, LaggedEvent and EndedEvent.");

/// @brief One event with its place in the order.
struct Event {
    /// @brief The number of the event within its subscription. It grows by one for every event the library makes for the
    /// subscription, so a gap between two numbers delivered is a count of the events replaced while they waited.
    std::uint64_t sequence = 0;
    /// @brief What happened.
    EventBody body{};
};

/// @brief Receives the events of a subscription; the one delivery of the library, whatever the events are.
/// @details The library calls a sink from a thread of its own, one thread for each subscription, so two events of one
/// subscription are never delivered at the same time and arrive in the order of their queue. A sink may be slow: the queue holds
/// what waits, and a sink that falls behind by more than the queue holds, 64 events by default, receives an event that says how many
/// it missed, in their place. Two sinks must not cancel the subscription of each other from their own calls at the same time, since each
/// cancel waits for the call under way of the other. The last event of a subscription that was not cancelled says that it ended, and is delivered once. A sink may call any function of the
/// session it listens to, with no lock of the library held, and may destroy or cancel its own subscription, which takes
/// effect when it returns; it must not destroy the session. One sink may serve several subscriptions, in which case it is
/// called from several threads at once.
/// @tparam TEvent The type of event the sink receives.
template <class TEvent>
class Sink {
public:
    /// @brief The type of event the sink receives.
    using event_type = TEvent;

    /// @brief Destroys the sink.
    virtual ~Sink() = default;

    /// @brief Receives one event.
    /// @param event The event, valid during the call only.
    virtual void deliver(const TEvent& event) noexcept = 0;

protected:
    /// @brief Only a derived class makes a sink.
    Sink() = default;
    /// @brief Makes a sink as a copy of another, for a derived class.
    /// @param other The sink to copy.
    Sink(const Sink& other) = default;
    /// @brief Copies another sink into this one, for a derived class.
    /// @param other The sink to copy.
    /// @return This sink.
    Sink& operator=(const Sink& other) = default;
};

/// @brief The sink of the events of a session.
using EventSink = Sink<Event>;

/// @brief Names the event bodies that report a kind of event, which a typed sink can ask for.
/// @tparam TBody The body.
template <class TBody>
concept KindedEvent = requires { requires kind_of(EventBody{TBody{}}).has_value(); };

/// @brief Narrows a sink of one kind of event to the sink of a session.
/// @details A consumer of `TBody` is a consumer of every event that holds a `TBody`, so `Sink<TBody>` stands where `Sink<Event>` is
/// asked for, the way a parameter type is contravariant: the adapter hands over the events that hold a `TBody` and drops the others.
/// It keeps the promise of `Sink`: one call at a time, in order, nothing thrown. `Session::subscribe_to` asks the session for the
/// one kind it needs.
///
/// C++ declares no variance on a class template, so `Sink<TBody>` and `Sink<Event>` are unrelated types and the substitution exists
/// only through an adapter that performs it. This is that adapter, written for the one projection the library has, an event to the
/// body it holds. A general adapter over any pair of event types, projecting through a callable, was left out: nothing
/// needs a second projection, and the first consumer that does is the reason to add it, not a guess about one.
/// @tparam TBody The body the target receives; it must report a kind, so `LaggedEvent` and `EndedEvent` are not accepted.
template <KindedEvent TBody>
class TypedSink final : public EventSink {
public:
    /// @brief Makes the adapter.
    /// @param target Receives the bodies; a null target receives none, so a sink made over it drops every event. `Session::subscribe_to`
    /// refuses a null target with `Error::invalid_option` before it makes the adapter.
    explicit TypedSink(std::shared_ptr<Sink<TBody>> target) noexcept : target_(std::move(target)) {}

    /// @brief Hands the body of an event to the target when it holds a `TBody`.
    /// @param event The event, valid during the call only.
    void deliver(const Event& event) noexcept override
    {
        if (target_ == nullptr) { return; }
        if (const auto* body = std::get_if<TBody>(&event.body)) { target_->deliver(*body); }
    }

    /// @brief Gets the one kind of event the target receives.
    /// @return The selection of that kind.
    [[nodiscard]] static constexpr EventKinds kinds() noexcept { return EventKinds{*kind_of(EventBody{TBody{}})}; }

private:
    std::shared_ptr<Sink<TBody>> target_;
};

/// @brief Connects a sink to the events of a session; destroying it disconnects them.
/// @details A subscription is moved, never copied. The one type serves every kind of event: the events of a session, the pages of a
/// teletext channel. When its session is destroyed the sink receives its last event, which says that it ended, and the
/// subscription is void; cancelling a void subscription is not an error. The sink is kept alive by the subscription for as long as it
/// is connected.
class QVNTUNER_API Subscription {
public:
    /// @brief Takes over the connection of another subscription, which is left empty and may only be destroyed or assigned to.
    /// @param other The subscription to take from.
    Subscription(Subscription&& other) noexcept;
    /// @brief Takes over the connection of another subscription after cancelling the one this subscription holds.
    /// @param other The subscription to take from, which is left empty.
    /// @return This subscription.
    Subscription& operator=(Subscription&& other) noexcept;
    /// @brief Refuses a copy: a subscription is the one connection of its sink.
    /// @param other The subscription.
    Subscription(const Subscription& other) = delete;
    /// @brief Refuses a copy: a subscription is the one connection of its sink.
    /// @param other The subscription.
    /// @return Nothing; the function is deleted.
    Subscription& operator=(const Subscription& other) = delete;
    /// @brief Cancels the subscription.
    ~Subscription();

    /// @brief Disconnects the sink now.
    /// @details Called from a thread other than the delivery thread, it returns after the delivery under way has returned, so
    /// no call of the sink follows it. Called from the sink, it returns at once and no call follows the one under way. Cancelling
    /// twice is not an error.
    void cancel() noexcept;

    /// @brief Tells whether the sink is still connected.
    /// @return False once the subscription was cancelled or its session is gone.
    [[nodiscard]] bool active() const noexcept;

private:
    struct State;
    friend class SessionAccess;
    explicit Subscription(std::shared_ptr<State> state) noexcept;

    std::shared_ptr<State> state_;
};

} // namespace qvntuner
