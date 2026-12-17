#include <memory>
#include <optional>
#include <type_traits>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "application/event_dispatcher.hpp"
#include "qvntuner/events.hpp"
#include "qvntuner/teletext.hpp"

using namespace qvntuner;

namespace {

/// @brief Keeps the bodies it is given.
/// @tparam TBody The body.
template <class TBody>
class Collect final : public Sink<TBody> {
public:
    /// @inheritdoc
    void deliver(const TBody& body) noexcept override { received.push_back(body); }
    /// @brief The bodies, in order.
    std::vector<TBody> received;
};

/// @brief A receiver whose delivery may throw.
struct Throws {
    /// @brief Takes an event.
    void deliver(const Event&) {}
};

/// @brief A receiver whose delivery does not throw.
struct Silent {
    /// @brief Takes an event.
    void deliver(const Event&) noexcept {}
};

/// @brief A receiver of another kind of event.
struct Wrong {
    /// @brief Takes a number.
    void deliver(int) noexcept {}
};

} // namespace

static_assert(qvn::application::EventReceiver<EventSink, Event>);
static_assert(qvn::application::EventReceiver<TeletextSink, TeletextEvent>);
static_assert(qvn::application::EventReceiver<Silent, Event>);
static_assert(!qvn::application::EventReceiver<Throws, Event>, "A receiver that may throw is refused.");
static_assert(!qvn::application::EventReceiver<Wrong, Event>, "A receiver of another event is refused.");
static_assert(KindedEvent<ScanEvent>);
static_assert(KindedEvent<TunerEvent>);
static_assert(!KindedEvent<LaggedEvent>);
static_assert(!KindedEvent<EndedEvent>);
static_assert(!KindedEvent<int>);

TEST_CASE("A typed sink hands over the bodies of its alternative and drops every other, in order", "[events][typed]")
{
    const auto target = std::make_shared<Collect<LeaseEvent>>();
    TypedSink<LeaseEvent> sink(target);
    sink.deliver(Event{1, ScanEvent{}});
    sink.deliver(Event{2, LeaseEvent{LeaseChange::taken, 5, 0}});
    sink.deliver(Event{3, LaggedEvent{4}});
    sink.deliver(Event{4, LeaseEvent{LeaseChange::released, 5, 0}});
    sink.deliver(Event{5, EndedEvent{}});
    REQUIRE(target->received.size() == 2);
    CHECK(target->received[0].change == LeaseChange::taken);
    CHECK(target->received[1].change == LeaseChange::released);
}

TEST_CASE("A typed sink asks for exactly the kind of its alternative, one for each kind", "[events][typed]")
{
    CHECK(TypedSink<ScanEvent>::kinds() == EventKinds{EventKind::scan});
    CHECK(TypedSink<LineupEvent>::kinds() == EventKinds{EventKind::lineup});
    CHECK(TypedSink<DeviceEvent>::kinds() == EventKinds{EventKind::device});
    CHECK(TypedSink<GuideUpdateEvent>::kinds() == EventKinds{EventKind::guide});
    CHECK(TypedSink<LeaseEvent>::kinds() == EventKinds{EventKind::lease});
    CHECK(TypedSink<TunerEvent>::kinds() == EventKinds{EventKind::tuner});
}

TEST_CASE("One target may stand behind two typed sinks of the same alternative and hears each sink once", "[events][typed]")
{
    const auto target = std::make_shared<Collect<TunerEvent>>();
    TypedSink<TunerEvent> first(target);
    TypedSink<TunerEvent> second(target);
    first.deliver(Event{1, TunerEvent{0, TunerUse::viewing, 5}});
    CHECK(target->received.size() == 1);
    second.deliver(Event{1, TunerEvent{1, TunerUse::free, std::nullopt}});
    CHECK(target->received.size() == 2);
}

static_assert(std::is_nothrow_constructible_v<TypedSink<LeaseEvent>, std::shared_ptr<Sink<LeaseEvent>>>, "Making a typed sink never throws.");

TEST_CASE("A typed sink over a null target is made without throwing and drops every event, which no event can make it dereference", "[events][typed]")
{
    TypedSink<LeaseEvent> sink{std::shared_ptr<Sink<LeaseEvent>>{}};

    sink.deliver(Event{1, LeaseEvent{LeaseChange::taken, 5, 0}});
    sink.deliver(Event{2, ScanEvent{}});
    sink.deliver(Event{3, EndedEvent{}});
    SUCCEED("No event reached a target.");
}

TEST_CASE("A kind cast from a number that names none selects nothing and is contained by no selection", "[events][kinds]")
{
    const auto beyond = static_cast<EventKind>(event_kind_count);
    const auto far_beyond = static_cast<EventKind>(255);
    static_assert(!EventKinds::all().contains(static_cast<EventKind>(event_kind_count)));
    static_assert(EventKinds{}.with(static_cast<EventKind>(200)) == EventKinds{});
    CHECK_FALSE(EventKinds::all().contains(beyond));
    CHECK_FALSE(EventKinds::all().contains(far_beyond));
    CHECK(EventKinds{beyond, far_beyond} == EventKinds{});
    CHECK(EventKinds{EventKind::scan}.with(far_beyond) == EventKinds{EventKind::scan});
}