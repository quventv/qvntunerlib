#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "cabi/callback_sink.hpp"

using qvn::cabi::CallbackSink;
using namespace qvntuner;

namespace {

/// @brief What the functions of a sink heard.
struct Seen {
    /// @brief The names of the kinds heard, in order.
    std::vector<std::string> calls;
    /// @brief The sequences heard, in order.
    std::vector<std::uint64_t> sequences;
    /// @brief The reason the last ended event gave.
    std::uint32_t reason = 99;
    /// @brief The count the last lagged event gave.
    std::uint64_t missed = 0;
    /// @brief The outcome the last scan event gave.
    std::uint32_t scan_outcome = 99;
};

/// @brief Notes an event of any kind.
/// @tparam Record The record of the event.
/// @param user The `Seen` of the case.
/// @param sequence The sequence of the event.
/// @param name The name of the kind.
template <typename Record>
void note(void* user, std::uint64_t sequence, const char* name, const Record*)
{
    auto& seen = *static_cast<Seen*>(user);
    seen.calls.emplace_back(name);
    seen.sequences.push_back(sequence);
}

/// @brief Hears a scan event.
/// @param user The `Seen` of the case.
/// @param sequence The sequence of the event.
/// @param event The record.
void on_scan(void* user, uint64_t sequence, const qvn_scan_event* event)
{
    note(user, sequence, "scan", event);
    static_cast<Seen*>(user)->scan_outcome = event->outcome;
}


/// @brief Hears a lineup event.
/// @param user The `Seen` of the case.
/// @param sequence The sequence of the event.
/// @param event The record.
void on_lineup(void* user, uint64_t sequence, const qvn_lineup_event* event) { note(user, sequence, "lineup", event); }

/// @brief Hears a device event.
/// @param user The `Seen` of the case.
/// @param sequence The sequence of the event.
/// @param event The record.
void on_device(void* user, uint64_t sequence, const qvn_device_event* event) { note(user, sequence, "device", event); }

/// @brief Hears a guide event.
/// @param user The `Seen` of the case.
/// @param sequence The sequence of the event.
/// @param event The record.
void on_guide(void* user, uint64_t sequence, const qvn_guide_update_event* event) { note(user, sequence, "guide", event); }

/// @brief Hears a lease event.
/// @param user The `Seen` of the case.
/// @param sequence The sequence of the event.
/// @param event The record.
void on_lease(void* user, uint64_t sequence, const qvn_lease_event* event) { note(user, sequence, "lease", event); }

/// @brief Hears a tuner event.
/// @param user The `Seen` of the case.
/// @param sequence The sequence of the event.
/// @param event The record.
void on_tuner(void* user, uint64_t sequence, const qvn_tuner_event* event) { note(user, sequence, "tuner", event); }

/// @brief Hears a lagged event.
/// @param user The `Seen` of the case.
/// @param sequence The sequence of the event.
/// @param event The record.
void on_lagged(void* user, uint64_t sequence, const qvn_lagged_event* event)
{
    note(user, sequence, "lagged", event);
    static_cast<Seen*>(user)->missed = event->missed;
}

/// @brief Hears an ended event.
/// @param user The `Seen` of the case.
/// @param sequence The sequence of the event.
/// @param event The record.
void on_ended(void* user, uint64_t sequence, const qvn_ended_event* event)
{
    note(user, sequence, "ended", event);
    static_cast<Seen*>(user)->reason = event->reason;
}

/// @brief Makes callbacks with every function set.
/// @param seen What the functions note their calls in.
/// @return The callbacks.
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

/// @brief Keeps a copy of the record each function was given, since a record is valid during the call only.
struct Copies {
    /// @brief The last scan record.
    qvn_scan_event scan{};
    /// @brief The last line-up record.
    qvn_lineup_event lineup{};
    /// @brief The last device record.
    qvn_device_event device{};
    /// @brief The last guide record.
    qvn_guide_update_event guide{};
    /// @brief The last lease record.
    qvn_lease_event lease{};
    /// @brief The last tuner record.
    qvn_tuner_event tuner{};
};

/// @brief Keeps a scan record.
/// @param user The `Copies` of the case.
/// @param event The record.
void keep_scan(void* user, uint64_t, const qvn_scan_event* event) { static_cast<Copies*>(user)->scan = *event; }

/// @brief Keeps a line-up record.
/// @param user The `Copies` of the case.
/// @param event The record.
void keep_lineup(void* user, uint64_t, const qvn_lineup_event* event) { static_cast<Copies*>(user)->lineup = *event; }

/// @brief Keeps a device record.
/// @param user The `Copies` of the case.
/// @param event The record.
void keep_device(void* user, uint64_t, const qvn_device_event* event) { static_cast<Copies*>(user)->device = *event; }

/// @brief Keeps a guide record.
/// @param user The `Copies` of the case.
/// @param event The record.
void keep_guide(void* user, uint64_t, const qvn_guide_update_event* event) { static_cast<Copies*>(user)->guide = *event; }

/// @brief Keeps a lease record.
/// @param user The `Copies` of the case.
/// @param event The record.
void keep_lease(void* user, uint64_t, const qvn_lease_event* event) { static_cast<Copies*>(user)->lease = *event; }

/// @brief Keeps a tuner record.
/// @param user The `Copies` of the case.
/// @param event The record.
void keep_tuner(void* user, uint64_t, const qvn_tuner_event* event) { static_cast<Copies*>(user)->tuner = *event; }

/// @brief Makes callbacks that keep a copy of each record.
/// @param copies Receives the copies.
/// @return The callbacks.
qvn_event_callbacks keeping(Copies& copies)
{
    qvn_event_callbacks callbacks{};
    callbacks.struct_size = sizeof(qvn_event_callbacks);
    callbacks.user = &copies;
    callbacks.on_scan = keep_scan;
    callbacks.on_lineup = keep_lineup;
    callbacks.on_device = keep_device;
    callbacks.on_guide = keep_guide;
    callbacks.on_lease = keep_lease;
    callbacks.on_tuner = keep_tuner;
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

TEST_CASE("Each record carries every field of its event and the size of the structure the library compiled", "[cabi][events][records]")
{
    Copies copies;
    CallbackSink sink(keeping(copies));
    sink.deliver(Event{1, ScanEvent{true, 3, 4, 9, ScanOutcome::completed}});
    sink.deliver(Event{2, LineupEvent{LineupOrigin::scanned, 12}});
    sink.deliver(Event{3, DeviceEvent{DeviceChange::removed, 5, DeviceState::removed}});
    sink.deliver(Event{4, GuideUpdateEvent{GuideChange::refresh_finished, 33, GuideRefreshOutcome::interrupted}});
    sink.deliver(Event{5, LeaseEvent{LeaseChange::expired, 7, 2}});
    sink.deliver(Event{6, TunerEvent{3, TunerUse::scanning, 8}});

    CHECK(copies.scan.struct_size == sizeof(qvn_scan_event));
    CHECK(copies.scan.finished == 1);
    CHECK(copies.scan.outcome == QVN_SCAN_COMPLETED);
    CHECK(copies.scan.asked == 3);
    CHECK(copies.scan.total == 4);
    CHECK(copies.scan.services == 9);
    CHECK(copies.scan.reserved == 0);
    CHECK(copies.lineup.struct_size == sizeof(qvn_lineup_event));
    CHECK(copies.lineup.origin == QVN_LINEUP_SCANNED);
    CHECK(copies.lineup.channels == 12);
    CHECK(copies.device.struct_size == sizeof(qvn_device_event));
    CHECK(copies.device.change == QVN_DEVICE_CHANGE_REMOVED);
    CHECK(copies.device.state == QVN_DEVICE_REMOVED);
    CHECK(copies.device.ordinal == 5);
    CHECK(copies.guide.struct_size == sizeof(qvn_guide_update_event));
    CHECK(copies.guide.change == QVN_GUIDE_CHANGE_REFRESH_FINISHED);
    CHECK(copies.guide.outcome == QVN_REFRESH_INTERRUPTED);
    CHECK(copies.guide.events == 33);
    CHECK(copies.lease.struct_size == sizeof(qvn_lease_event));
    CHECK(copies.lease.change == QVN_LEASE_CHANGE_EXPIRED);
    CHECK(copies.lease.channel == 7);
    CHECK(copies.lease.tuner == 2);
    CHECK(copies.tuner.struct_size == sizeof(qvn_tuner_event));
    CHECK(copies.tuner.use == QVN_TUNER_SCANNING);
    CHECK(copies.tuner.has_channel == 1);
    CHECK(copies.tuner.channel == 8);
    CHECK(copies.tuner.index == 3);

    sink.deliver(Event{7, TunerEvent{4, TunerUse::free, std::nullopt}});
    CHECK(copies.tuner.has_channel == 0);
    CHECK(copies.tuner.channel == 0);
    CHECK(copies.tuner.index == 4);
}

TEST_CASE("A structure larger than the one the library knows is read as far as the library knows and delivers as the current one", "[cabi][events]")
{
    /// @brief A structure of a later version: the known one and bytes after it.
    struct Newer {
        /// @brief The part the library knows.
        qvn_event_callbacks known;
        /// @brief The part it does not.
        std::array<std::uint8_t, 64> later;
    };
    Seen seen;
    Newer newer{};
    newer.known = every(seen);
    newer.known.struct_size = sizeof(Newer);
    newer.later.fill(0xAB);
    CallbackSink sink(newer.known);
    CHECK(sink.kinds() == EventKinds::all());
    sink.deliver(Event{1, LeaseEvent{}});
    sink.deliver(Event{2, EndedEvent{}});
    CHECK(seen.calls == std::vector<std::string>{"lease", "ended"});
}