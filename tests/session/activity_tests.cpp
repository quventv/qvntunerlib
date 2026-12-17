#include <cstddef>
#include <optional>
#include <variant>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "session/activity.hpp"

using namespace qvntuner;
using qvn::session::ActivityDiff;
using qvn::session::ActivitySnapshot;

namespace {

/// @brief Makes a snapshot of an idle session.
/// @param tuners The number of tuners.
/// @return The snapshot.
ActivitySnapshot quiet(std::size_t tuners = 2)
{
    ActivitySnapshot snapshot;
    for (std::size_t index = 0; index < tuners; ++index) { snapshot.tuners.push_back(TunerOccupancy{index}); }
    return snapshot;
}

/// @brief Makes a device.
/// @param state The state.
/// @return The device.
Device device(DeviceState state)
{
    Device made;
    made.name = "Stick";
    made.state = state;
    return made;
}

/// @brief Takes the one event of a list, as the body asked for.
/// @tparam Body The body the event must hold.
/// @param events The events.
/// @return The body.
template <class Body>
Body only(const std::vector<EventBody>& events)
{
    REQUIRE(events.size() == 1);
    REQUIRE(std::holds_alternative<Body>(events.front()));
    return std::get<Body>(events.front());
}

} // namespace

TEST_CASE("Two snapshots that are the same make no event", "[activity]")
{
    CHECK(ActivityDiff::between(quiet(), quiet()).empty());
}

TEST_CASE("The progress of a scan is an event, and so is each change of its counts", "[activity]")
{
    auto before = quiet();
    auto after = quiet();
    after.scan.running = true;
    after.scan.asked = 3;
    after.scan.total = 40;
    after.scan.services = 12;
    const auto& started = only<ScanEvent>(ActivityDiff::between(before, after));
    CHECK_FALSE(started.finished);
    CHECK(started.asked == 3);
    CHECK(started.total == 40);
    CHECK(started.services == 12);
    CHECK(started.outcome == ScanOutcome::none);

    before = after;
    after.scan.services = 13;
    CHECK(only<ScanEvent>(ActivityDiff::between(before, after)).services == 13);
}

TEST_CASE("A scan that ends is one event that carries how it ended, and it is not told twice", "[activity]")
{
    auto running = quiet();
    running.scan.running = true;
    running.scan.asked = 39;
    running.scan.total = 40;
    auto ended = running;
    ended.scan.running = false;
    ended.scan.asked = 40;
    ended.scan.outcome = ScanOutcome::completed;
    ended.scan.generation = 1;
    const auto& event = only<ScanEvent>(ActivityDiff::between(running, ended));
    CHECK(event.finished);
    CHECK(event.outcome == ScanOutcome::completed);
    CHECK(event.asked == 40);
    CHECK(ActivityDiff::between(ended, ended).empty());
}

TEST_CASE("A scan that began and ended between two readings reads as ended", "[activity]")
{
    auto before = quiet();
    auto after = quiet();
    after.scan.generation = 2;
    after.scan.outcome = ScanOutcome::nothing_found;
    const auto& event = only<ScanEvent>(ActivityDiff::between(before, after));
    CHECK(event.finished);
    CHECK(event.outcome == ScanOutcome::nothing_found);
}

TEST_CASE("A change of the line-up is an event with its origin and its channels", "[activity]")
{
    auto after = quiet();
    after.origin = LineupOrigin::scanned;
    after.channels = 315;
    const auto& event = only<LineupEvent>(ActivityDiff::between(quiet(), after));
    CHECK(event.origin == LineupOrigin::scanned);
    CHECK(event.channels == 315);
}

TEST_CASE("The guide tells an update, and the end of a refresh once with how it ended", "[activity]")
{
    auto before = quiet();
    auto after = quiet();
    after.refresh.events = 100;
    const auto& update = only<GuideUpdateEvent>(ActivityDiff::between(before, after));
    CHECK(update.change == GuideChange::updated);
    CHECK(update.events == 100);
    CHECK(update.outcome == GuideRefreshOutcome::none);

    before.refresh.running = true;
    after.refresh.running = false;
    after.refresh.outcome = GuideRefreshOutcome::completed;
    const auto& finished = only<GuideUpdateEvent>(ActivityDiff::between(before, after));
    CHECK(finished.change == GuideChange::refresh_finished);
    CHECK(finished.outcome == GuideRefreshOutcome::completed);
    CHECK(finished.events == 100);
}

TEST_CASE("A tuner is told when what holds it or its channel changes, and not when only its counters do", "[activity]")
{
    auto before = quiet();
    auto after = quiet();
    after.tuners[1].use = TunerUse::viewing;
    after.tuners[1].channel = 5;
    const auto& event = only<TunerEvent>(ActivityDiff::between(before, after));
    CHECK(event.index == 1);
    CHECK(event.use == TunerUse::viewing);
    CHECK(event.channel == 5);

    before = after;
    after.tuners[1].bytes = 1'000'000;
    after.tuners[1].viewers = 3;
    after.tuners[1].continuity_errors = 9;
    CHECK(ActivityDiff::between(before, after).empty());
    after.tuners[1].channel = 6;
    CHECK(only<TunerEvent>(ActivityDiff::between(before, after)).channel == 6);
}

TEST_CASE("Snapshots with different numbers of tuners compare the ones they share", "[activity]")
{
    auto after = quiet(3);
    after.tuners[0].use = TunerUse::scanning;
    const auto& event = only<TunerEvent>(ActivityDiff::between(quiet(2), after));
    CHECK(event.index == 0);
}

TEST_CASE("A device that appears, goes, comes back or changes state is an event with its position", "[activity]")
{
    auto before = quiet();
    before.devices = std::vector<Device>{device(DeviceState::ready)};

    auto added = before;
    added.devices->push_back(device(DeviceState::ready));
    const auto& appeared = only<DeviceEvent>(ActivityDiff::between(before, added));
    CHECK(appeared.change == DeviceChange::added);
    CHECK(appeared.ordinal == 1);

    auto removed = before;
    (*removed.devices)[0].state = DeviceState::removed;
    const auto& gone = only<DeviceEvent>(ActivityDiff::between(before, removed));
    CHECK(gone.change == DeviceChange::removed);
    CHECK(gone.state == DeviceState::removed);

    const auto& back = only<DeviceEvent>(ActivityDiff::between(removed, before));
    CHECK(back.change == DeviceChange::added);
    CHECK(back.ordinal == 0);

    auto locked = before;
    (*locked.devices)[0].state = DeviceState::locked;
    const auto& changed = only<DeviceEvent>(ActivityDiff::between(before, locked));
    CHECK(changed.change == DeviceChange::state);
    CHECK(changed.state == DeviceState::locked);
}

TEST_CASE("Devices are compared only when both snapshots hold them", "[activity]")
{
    auto with = quiet();
    with.devices = std::vector<Device>{device(DeviceState::ready)};
    auto changed = with;
    (*changed.devices)[0].state = DeviceState::removed;
    CHECK(ActivityDiff::between(quiet(), changed).empty());
    CHECK(ActivityDiff::between(changed, quiet()).empty());
}

TEST_CASE("Several changes at once come in the order scan, line-up, guide, tuners, devices", "[activity]")
{
    auto before = quiet();
    before.devices = std::vector<Device>{device(DeviceState::ready)};
    auto after = before;
    after.scan.running = true;
    after.origin = LineupOrigin::restored;
    after.refresh.events = 5;
    after.tuners[0].use = TunerUse::viewing;
    (*after.devices)[0].state = DeviceState::tuning;
    const auto events = ActivityDiff::between(before, after);
    REQUIRE(events.size() == 5);
    CHECK(std::holds_alternative<ScanEvent>(events[0]));
    CHECK(std::holds_alternative<LineupEvent>(events[1]));
    CHECK(std::holds_alternative<GuideUpdateEvent>(events[2]));
    CHECK(std::holds_alternative<TunerEvent>(events[3]));
    CHECK(std::holds_alternative<DeviceEvent>(events[4]));
}

TEST_CASE("A scan that ends as another begins between two readings is told as ended, and the next as under way, in that order", "[activity]")
{
    auto before = quiet();
    before.scan.running = true;
    before.scan.generation = 3;
    before.scan.asked = 5;
    before.scan.total = 10;
    before.scan.services = 2;
    auto after = before;
    after.scan.generation = 4;
    // The status still says how the old scan ended.
    after.scan.outcome = ScanOutcome::interrupted;
    const auto events = ActivityDiff::between(before, after);
    REQUIRE(events.size() == 2);
    REQUIRE(std::holds_alternative<ScanEvent>(events[0]));
    REQUIRE(std::holds_alternative<ScanEvent>(events[1]));
    const auto& old = std::get<ScanEvent>(events[0]);
    const auto& next = std::get<ScanEvent>(events[1]);
    CHECK(old.finished);
    CHECK(old.asked == 5);
    CHECK(old.services == 2);
    CHECK(old.outcome == ScanOutcome::interrupted);
    CHECK_FALSE(next.finished);
    CHECK(next.outcome == ScanOutcome::none);
    CHECK(ActivityDiff::between(after, after).empty());
}

TEST_CASE("A scan that went on from one generation to the same one tells nothing more than its progress", "[activity]")
{
    auto before = quiet();
    before.scan.running = true;
    before.scan.generation = 3;
    auto after = before;
    after.scan.asked = 1;
    const auto& event = only<ScanEvent>(ActivityDiff::between(before, after));
    CHECK_FALSE(event.finished);
}

TEST_CASE("A generation taken by a start that was refused reads as an end with no outcome, which the generation alone cannot tell apart", "[activity]")
{
    auto before = quiet();
    auto after = quiet();
    after.scan.generation = 1;
    const auto& event = only<ScanEvent>(ActivityDiff::between(before, after));
    CHECK(event.finished);
    CHECK(event.outcome == ScanOutcome::none);
}

TEST_CASE("A device that keeps its state and changes its connection is told as a change of state", "[activity]")
{
    auto before = quiet();
    before.devices = std::vector<Device>{device(DeviceState::ready)};
    auto after = before;
    (*after.devices)[0].connection = DeviceConnection::network;
    const auto& event = only<DeviceEvent>(ActivityDiff::between(before, after));
    CHECK(event.change == DeviceChange::state);
    CHECK(event.state == DeviceState::ready);
    CHECK(event.ordinal == 0);
}

TEST_CASE("A list of devices that gets shorter tells nothing, and a refresh of the guide that began and ended between two readings tells no end", "[activity]")
{
    auto before = quiet();
    before.devices = std::vector<Device>{device(DeviceState::ready), device(DeviceState::ready)};
    auto after = quiet();
    after.devices = std::vector<Device>{device(DeviceState::ready)};
    CHECK(ActivityDiff::between(before, after).empty());

    // A refresh has no generation: the limit the documents state.
    auto idle = quiet();
    idle.refresh.events = 7;
    CHECK(ActivityDiff::between(idle, idle).empty());
}