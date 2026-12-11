#pragma once

/// @file
/// @brief Defines the events a session reports, the sink that receives them and the subscription that connects the two.

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <optional>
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

/// @brief Selects the kinds of event a subscription receives.
/// @details `LaggedEvent` is no kind: it is delivered whatever the selection, since it says that the others were lost.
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

    /// @brief Selects every kind this version names.
    /// @return The selection.
    [[nodiscard]] static constexpr EventKinds all() noexcept
    {
        return {EventKind::scan, EventKind::lineup, EventKind::device, EventKind::guide, EventKind::lease, EventKind::tuner};
    }

    /// @brief Tells whether a kind is selected.
    /// @param kind The kind.
    /// @return True when it is.
    [[nodiscard]] constexpr bool contains(EventKind kind) const noexcept { return (bits_ & bit_of(kind)) != 0; }

    /// @brief Tells whether nothing is selected.
    /// @return True when no kind is.
    [[nodiscard]] constexpr bool empty() const noexcept { return bits_ == 0; }

    /// @brief Compares two selections.
    /// @param other The other selection.
    /// @return True when the same kinds are selected.
    [[nodiscard]] friend constexpr bool operator==(EventKinds, EventKinds) noexcept = default;

private:
    [[nodiscard]] static constexpr std::uint32_t bit_of(EventKind kind) noexcept { return std::uint32_t{1} << static_cast<unsigned>(kind); }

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
/// @details The queue of a subscription holds 64 events. When it is full the queue is emptied and this event is delivered in
/// its place, once; the reader then asks for the state it follows instead of replaying what it missed.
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
/// what waits, and a sink that falls behind by 64 events receives an event that says how many it missed, in their place. The
/// last event of a subscription that was not cancelled says that it ended, and is delivered once. A sink may call any function of the
/// session it listens to, with no lock of the library held, and may destroy or cancel its own subscription, which takes
/// effect when it returns; it must not destroy the session. One sink may serve several subscriptions, in which case it is
/// called from several threads at once.
///
/// A sink is contravariant in its event: a sink of a wider type serves a subscription of a narrower one, through `narrow`.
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

/// @brief Serves a subscription of a narrower event type with a sink of a wider one.
/// @tparam TNarrow The type of event the subscription delivers.
/// @tparam TWide The type of event the wrapped sink receives; a `TNarrow` converts to it without a copy that changes it.
template <class TNarrow, class TWide>
    requires std::convertible_to<const TNarrow&, const TWide&>
class NarrowedSink final : public Sink<TNarrow> {
public:
    /// @brief Wraps a sink.
    /// @param wide The sink to deliver to; it is held until this sink is destroyed.
    explicit NarrowedSink(std::shared_ptr<Sink<TWide>> wide) noexcept : wide_(std::move(wide)) {}

    /// @brief Passes an event to the wrapped sink.
    /// @param event The event.
    void deliver(const TNarrow& event) noexcept override
    {
        if (wide_) { wide_->deliver(event); }
    }

private:
    std::shared_ptr<Sink<TWide>> wide_;
};

/// @brief Makes a sink of a narrower event type out of a sink of a wider one.
/// @tparam TNarrow The type of event the subscription delivers.
/// @tparam TWide The type of event the sink receives.
/// @param wide The sink to deliver to.
/// @return A sink that holds `wide`.
template <class TNarrow, class TWide>
    requires std::convertible_to<const TNarrow&, const TWide&>
[[nodiscard]] std::shared_ptr<Sink<TNarrow>> narrow(std::shared_ptr<Sink<TWide>> wide)
{
    return std::make_shared<NarrowedSink<TNarrow, TWide>>(std::move(wide));
}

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
