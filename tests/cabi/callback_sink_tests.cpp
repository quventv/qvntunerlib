#include <cstdint>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "cabi/callback_sink.hpp"

using qvn::cabi::CallbackSink;
using namespace qvntuner;

namespace {

struct Seen {
    std::vector<std::string> calls;
    std::vector<std::uint64_t> sequences;
    std::uint32_t reason = 99;
    std::uint64_t missed = 0;
    std::uint32_t scan_outcome = 99;
};

template <typename Record>
void note(void* user, std::uint64_t sequence, const char* name, const Record*)
{
    auto& seen = *static_cast<Seen*>(user);
    seen.calls.emplace_back(name);
    seen.sequences.push_back(sequence);
}

void on_scan(void* user, uint64_t sequence, const qvn_scan_event* event)
{
    note(user, sequence, "scan", event);
    static_cast<Seen*>(user)->scan_outcome = event->outcome;
}
void on_lineup(void* user, uint64_t sequence, const qvn_lineup_event* event) { note(user, sequence, "lineup", event); }
void on_device(void* user, uint64_t sequence, const qvn_device_event* event) { note(user, sequence, "device", event); }
void on_guide(void* user, uint64_t sequence, const qvn_guide_update_event* event) { note(user, sequence, "guide", event); }
void on_lease(void* user, uint64_t sequence, const qvn_lease_event* event) { note(user, sequence, "lease", event); }
void on_tuner(void* user, uint64_t sequence, const qvn_tuner_event* event) { note(user, sequence, "tuner", event); }
void on_lagged(void* user, uint64_t sequence, const qvn_lagged_event* event)
{
    note(user, sequence, "lagged", event);
    static_cast<Seen*>(user)->missed = event->missed;
}
void on_ended(void* user, uint64_t sequence, const qvn_ended_event* event)
{
    note(user, sequence, "ended", event);
    static_cast<Seen*>(user)->reason = event->reason;
}

qvn_event_callbacks every(Seen& seen)
{
    qvn_event_callbacks callbacks{};
    callbacks.struct_size = sizeof(qvn_event_callbacks);
    callbacks.user = &seen;
    callbacks.on_scan = on_scan;
    callbacks.on_lineup = on_lineup;
    callbacks.on_device = on_device;
    callbacks.on_guide = on_guide;
    callbacks.on_lease = on_lease;
    callbacks.on_tuner = on_tuner;
    callbacks.on_lagged = on_lagged;
    callbacks.on_ended = on_ended;
    return callbacks;
}

} // namespace

TEST_CASE("A sink with every function asks for every kind of event", "[cabi][events]")
{
    Seen seen;
    const CallbackSink sink(every(seen));
    CHECK(sink.kinds() == EventKinds::all());
}

TEST_CASE("A sink with no function, or with only the two that are delivered whatever the kinds, asks for no kind", "[cabi][events]")
{
    Seen seen;
    qvn_event_callbacks none{};
    none.struct_size = sizeof(qvn_event_callbacks);
    CHECK(CallbackSink(none).kinds().empty());
    none.on_lagged = on_lagged;
    none.on_ended = on_ended;
    CHECK(CallbackSink(none).kinds().empty());
    none.on_lease = on_lease;
    const CallbackSink sink(none);
    CHECK(sink.kinds().contains(EventKind::lease));
    CHECK_FALSE(sink.kinds().contains(EventKind::scan));
    CHECK(sink.kinds() == EventKinds{EventKind::lease});
}

TEST_CASE("Every event reaches the function of its kind with its sequence, and the lagged and ended events carry their fields", "[cabi][events]")
{
    Seen seen;
    CallbackSink sink(every(seen));
    sink.deliver(Event{1, ScanEvent{true, 3, 3, 9, ScanOutcome::completed}});
    sink.deliver(Event{2, LineupEvent{}});
    sink.deliver(Event{3, DeviceEvent{}});
    sink.deliver(Event{4, GuideUpdateEvent{}});
    sink.deliver(Event{5, LeaseEvent{}});
    sink.deliver(Event{6, TunerEvent{}});
    sink.deliver(Event{9, LaggedEvent{17}});
    sink.deliver(Event{10, EndedEvent{EndReason::session_closed}});
    CHECK(seen.calls == std::vector<std::string>{"scan", "lineup", "device", "guide", "lease", "tuner", "lagged", "ended"});
    CHECK(seen.sequences == std::vector<std::uint64_t>{1, 2, 3, 4, 5, 6, 9, 10});
    CHECK(seen.missed == 17);
    CHECK(seen.reason == QVN_END_SESSION_CLOSED);
    CHECK(seen.scan_outcome == QVN_SCAN_COMPLETED);
}

TEST_CASE("An event whose function is null is skipped and the others still arrive", "[cabi][events]")
{
    Seen seen;
    auto callbacks = every(seen);
    callbacks.on_scan = nullptr;
    CallbackSink sink(callbacks);
    sink.deliver(Event{1, ScanEvent{}});
    sink.deliver(Event{2, LeaseEvent{}});
    CHECK(seen.calls == std::vector<std::string>{"lease"});
}

TEST_CASE("A structure smaller than the current one is read as far as it goes and the rest stays null", "[cabi][events]")
{
    Seen seen;
    auto callbacks = every(seen);
    callbacks.struct_size = offsetof(qvn_event_callbacks, on_device);
    CallbackSink sink(callbacks);
    sink.deliver(Event{1, ScanEvent{}});
    sink.deliver(Event{2, DeviceEvent{}});
    CHECK(seen.calls == std::vector<std::string>{"scan"});
    CHECK(sink.kinds() == EventKinds{EventKind::scan, EventKind::lineup});
}