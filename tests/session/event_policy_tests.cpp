#include <algorithm>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <initializer_list>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <variant>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

#include "session/event_policy.hpp"

using namespace qvntuner;
using nlohmann::json;
using qvn::session::SessionEventPolicy;

namespace {

/// @brief The queue of a session.
using Queue = qvn::application::EventQueue<Event, SessionEventPolicy>;

/// @brief Reads the shared cases.
/// @return The cases.
json cases()
{
    std::ifstream file(QVN_CONTRACT_DIR "/tunerCases.json");
    return json::parse(file);
}

/// @brief Finds the value of an enumeration by its code.
/// @tparam Enumeration The enumeration.
/// @param code The code.
/// @param all Every value.
/// @return The value.
/// @exception std::invalid_argument No value has the code.
template <class Enumeration>
Enumeration named(const std::string& code, std::initializer_list<Enumeration> all)
{
    for (const Enumeration each : all) {
        if (code_of(each) == code) { return each; }
    }
    throw std::invalid_argument("the cases name a value this build does not know: " + code);
}

/// @brief Finds a change of a device by its code.
/// @param code The code.
/// @return The change.
/// @exception std::invalid_argument No change has the code.
DeviceChange change_of(const std::string& code)
{
    if (code == "added") { return DeviceChange::added; }
    if (code == "state") { return DeviceChange::state; }
    if (code == "removed") { return DeviceChange::removed; }
    throw std::invalid_argument("the cases name a device change this build does not know: " + code);
}

/// @brief Finds a change of a lease by its code.
/// @param code The code.
/// @return The change.
/// @exception std::invalid_argument No change has the code.
LeaseChange lease_change_of(const std::string& code)
{
    if (code == "taken") { return LeaseChange::taken; }
    if (code == "released") { return LeaseChange::released; }
    if (code == "expired") { return LeaseChange::expired; }
    throw std::invalid_argument("the cases name a lease change this build does not know: " + code);
}

/// @brief Finds a state of a device by its code.
/// @param code The code.
/// @return The state.
/// @exception std::invalid_argument No state has the code.
DeviceState state_of(const std::string& code)
{
    return named<DeviceState>(code, {DeviceState::ready, DeviceState::tuning, DeviceState::locked, DeviceState::removed, DeviceState::error});
}

/// @brief Finds the origin of a line-up by its code.
/// @param code The code.
/// @return The origin.
/// @exception std::invalid_argument No origin has the code.
LineupOrigin origin_of(const std::string& code)
{
    if (code == "empty") { return LineupOrigin::empty; }
    if (code == "restored") { return LineupOrigin::restored; }
    if (code == "scanned") { return LineupOrigin::scanned; }
    throw std::invalid_argument("the cases name a line-up origin this build does not know: " + code);
}

/// @brief Finds a change of the guide by its code.
/// @param code The code.
/// @return The change.
/// @exception std::invalid_argument No change has the code.
GuideChange guide_change_of(const std::string& code)
{
    if (code == "updated") { return GuideChange::updated; }
    if (code == "refresh_finished") { return GuideChange::refresh_finished; }
    throw std::invalid_argument("the cases name a guide change this build does not know: " + code);
}

/// @brief Finds a use of a tuner by its code.
/// @param code The code.
/// @return The use.
/// @exception std::invalid_argument No use has the code.
TunerUse use_of(const std::string& code)
{
    return named<TunerUse>(code, {TunerUse::free, TunerUse::viewing, TunerUse::recording, TunerUse::scanning, TunerUse::refreshing, TunerUse::probing});
}

/// @brief Finds a kind of event by its code.
/// @param code The code.
/// @return The kind.
/// @exception std::invalid_argument No kind has the code.
EventKind kind_named(const std::string& code)
{
    for (std::size_t index = 0; index < event_kind_count; ++index) {
        if (code_of(static_cast<EventKind>(index)) == code) { return static_cast<EventKind>(index); }
    }
    throw std::invalid_argument("the cases name a kind this build does not know: " + code);
}

/// @brief Makes the event a case states, with no number yet.
/// @param stated The event as the case states it.
/// @return The event.
/// @exception std::invalid_argument The case states a kind this test does not make.
Event event_of(const json& stated)
{
    const std::string kind = stated.at("kind");
    Event event;
    if (kind == "scan") {
        event.body = ScanEvent{stated.at("finished"), stated.value("asked", std::size_t{0}), 0, 0, ScanOutcome::none};
    } else if (kind == "device") {
        event.body = DeviceEvent{change_of(stated.at("change")), stated.at("ordinal"), state_of(stated.at("state"))};
    } else if (kind == "lease") {
        event.body = LeaseEvent{lease_change_of(stated.at("change")), stated.at("channel"), stated.at("tuner")};
    } else if (kind == "lineup") {
        event.body = LineupEvent{origin_of(stated.at("origin")), stated.at("channels")};
    } else if (kind == "guide") {
        event.body = GuideUpdateEvent{guide_change_of(stated.at("change")), stated.at("events"), GuideRefreshOutcome::none};
    } else if (kind == "tuner") {
        std::optional<std::uint32_t> channel;
        if (!stated.at("channel").is_null()) { channel = stated.at("channel").get<std::uint32_t>(); }
        event.body = TunerEvent{stated.at("index"), use_of(stated.at("use")), channel};
    } else {
        throw std::invalid_argument("the cases offer a kind this test does not make: " + kind);
    }
    return event;
}

/// @brief Describes a queued event the way a case describes a delivered one.
/// @param event The event.
/// @return The description.
json described(const Event& event)
{
    json shown{{"sequence", event.sequence}};
    std::visit(
        [&](const auto& body) {
            using Body = std::remove_cvref_t<decltype(body)>;
            if constexpr (std::same_as<Body, ScanEvent>) {
                shown["kind"] = "scan";
                shown["finished"] = body.finished;
                shown["asked"] = body.asked;
            } else if constexpr (std::same_as<Body, DeviceEvent>) {
                shown["kind"] = "device";
                shown["ordinal"] = body.ordinal;
                shown["state"] = std::string(code_of(body.state));
                shown["change"] = body.change == DeviceChange::added ? "added" : body.change == DeviceChange::state ? "state" : "removed";
            } else if constexpr (std::same_as<Body, LeaseEvent>) {
                shown["kind"] = "lease";
                shown["channel"] = body.channel;
                shown["tuner"] = body.tuner;
                shown["change"] = body.change == LeaseChange::taken ? "taken" : body.change == LeaseChange::released ? "released" : "expired";
            } else if constexpr (std::same_as<Body, LineupEvent>) {
                shown["kind"] = "lineup";
                shown["origin"] = body.origin == LineupOrigin::empty ? "empty" : body.origin == LineupOrigin::restored ? "restored" : "scanned";
                shown["channels"] = body.channels;
            } else if constexpr (std::same_as<Body, GuideUpdateEvent>) {
                shown["kind"] = "guide";
                shown["change"] = body.change == GuideChange::updated ? "updated" : "refresh_finished";
                shown["events"] = body.events;
            } else if constexpr (std::same_as<Body, TunerEvent>) {
                shown["kind"] = "tuner";
                shown["index"] = body.index;
                shown["use"] = std::string(code_of(body.use));
                shown["channel"] = body.channel ? json(*body.channel) : json(nullptr);
            } else if constexpr (std::same_as<Body, LaggedEvent>) {
                shown["kind"] = "lagged";
                shown["missed"] = body.missed;
            } else if constexpr (std::same_as<Body, EndedEvent>) {
                shown["kind"] = "ended";
                shown["reason"] = "session_closed";
            } else {
                shown["kind"] = "other";
            }
        },
        event.body);
    return shown;
}

} // namespace

TEST_CASE("Every scenario of the shared cases is replayed through the queue of a session", "[events][contract]")
{
    const auto shared = cases().at("eventQueue");
    const std::size_t capacity = shared.at("capacity");
    REQUIRE(shared.at("scenarios").size() >= 8);
    for (const auto& scenario : shared.at("scenarios")) {
        INFO(scenario.at("name").get<std::string>());
        std::vector<EventKind> selected;
        for (const std::string& code : scenario.at("kinds").get<std::vector<std::string>>()) { selected.push_back(kind_named(code)); }

        Queue queue(capacity);
        const auto offer = [&](const Event& event) {
            const auto kind = kind_of(event.body);
            if (kind.has_value() && std::ranges::find(selected, *kind) == selected.end()) { return; }
            (void)queue.offer(event);
        };
        if (scenario.contains("offerRepeated")) {
            const auto& repeated = scenario.at("offerRepeated");
            for (std::size_t count = 0; count < repeated.at("count").get<std::size_t>(); ++count) { offer(event_of(repeated.at("event"))); }
        }
        for (const auto& stated : scenario.at("offer")) { offer(event_of(stated)); }
        const bool cancelled = scenario.value("cancel", false);
        if (cancelled) {
            queue.clear();
        } else if (scenario.value("endSession", false)) {
            (void)queue.end();
        }

        std::vector<json> delivered;
        while (auto event = queue.take()) { delivered.push_back(described(*event)); }
        const auto& expected = scenario.at("delivered");
        REQUIRE(delivered.size() == expected.size());
        for (std::size_t index = 0; index < expected.size(); ++index) {
            for (const auto& [key, value] : expected[index].items()) {
                INFO("delivered " << index << " member " << key);
                REQUIRE(delivered[index].contains(key));
                CHECK(delivered[index].at(key) == value);
            }
        }
    }
}

TEST_CASE("A scan event that ends is never replaced and progress after it is queued", "[events]")
{
    Queue queue(64);
    (void)queue.offer(Event{0, ScanEvent{false, 1, 40, 0, ScanOutcome::none}});
    (void)queue.offer(Event{0, ScanEvent{true, 40, 40, 315, ScanOutcome::completed}});
    (void)queue.offer(Event{0, ScanEvent{false, 2, 40, 0, ScanOutcome::none}});
    CHECK(queue.size() == 2);
    const auto first = *queue.take();
    CHECK(std::get<ScanEvent>(first.body).finished);
    CHECK(first.sequence == 2);
}

TEST_CASE("Two device events about different devices never replace each other", "[events]")
{
    CHECK_FALSE(SessionEventPolicy::replaces(Event{1, DeviceEvent{DeviceChange::state, 0, DeviceState::tuning}},
        Event{2, DeviceEvent{DeviceChange::state, 1, DeviceState::locked}}));
    CHECK(SessionEventPolicy::replaces(Event{1, DeviceEvent{DeviceChange::state, 0, DeviceState::tuning}},
        Event{2, DeviceEvent{DeviceChange::removed, 0, DeviceState::removed}}));
    CHECK_FALSE(SessionEventPolicy::replaces(Event{1, DeviceEvent{DeviceChange::added, 0, DeviceState::ready}},
        Event{2, DeviceEvent{DeviceChange::state, 0, DeviceState::tuning}}));
}

TEST_CASE("Events of different alternatives never replace each other", "[events]")
{
    CHECK_FALSE(SessionEventPolicy::replaces(Event{1, ScanEvent{}}, Event{2, LineupEvent{}}));
    CHECK_FALSE(SessionEventPolicy::replaces(Event{1, TunerEvent{}}, Event{2, DeviceEvent{}}));
    CHECK(SessionEventPolicy::replaces(Event{1, TunerEvent{0, TunerUse::viewing, 5}}, Event{2, TunerEvent{0, TunerUse::free, std::nullopt}}));
    CHECK_FALSE(SessionEventPolicy::replaces(Event{1, TunerEvent{0, TunerUse::viewing, 5}}, Event{2, TunerEvent{1, TunerUse::free, std::nullopt}}));
}

static_assert(std::variant_size_v<EventBody> == 8, "An alternative added to the events needs a row in the table of replacements below.");

TEST_CASE("Each alternative of the events has its rule of replacement written down and read back", "[events][policy]")
{
    /// @brief Two events and whether the newer replaces the older.
    struct Row {
        /// @brief What the row says, for the report.
        const char* what;
        /// @brief The event in the queue.
        Event older;
        /// @brief The event offered.
        Event newer;
        /// @brief Whether the newer replaces the older.
        bool replaces;
    };
    const ScanEvent progress{false, 1, 40, 0, ScanOutcome::none};
    const ScanEvent finished{true, 40, 40, 315, ScanOutcome::completed};
    const std::vector<Row> rows{
        {"progress of a scan by progress of another", {1, progress}, {2, ScanEvent{false, 2, 40, 0, ScanOutcome::none}}, true},
        {"progress of a scan by its end", {1, progress}, {2, finished}, true},
        {"the end of a scan by progress", {1, finished}, {2, progress}, false},
        {"the end of a scan by another end", {1, finished}, {2, finished}, false},
        {"a line-up by a line-up", {1, LineupEvent{}}, {2, LineupEvent{LineupOrigin::scanned, 3}}, true},
        {"an update of the guide by an update", {1, GuideUpdateEvent{GuideChange::updated, 1, GuideRefreshOutcome::none}}, {2, GuideUpdateEvent{GuideChange::updated, 2, GuideRefreshOutcome::none}}, true},
        {"an update of the guide by the end of a refresh", {1, GuideUpdateEvent{GuideChange::updated, 1, GuideRefreshOutcome::none}}, {2, GuideUpdateEvent{GuideChange::refresh_finished, 2, GuideRefreshOutcome::completed}}, true},
        {"the end of a refresh by an update", {1, GuideUpdateEvent{GuideChange::refresh_finished, 1, GuideRefreshOutcome::completed}}, {2, GuideUpdateEvent{GuideChange::updated, 2, GuideRefreshOutcome::none}}, false},
        {"a lease by a lease", {1, LeaseEvent{LeaseChange::taken, 5, 0}}, {2, LeaseEvent{LeaseChange::taken, 5, 0}}, false},
        {"a change of a tuner by one of the same tuner", {1, TunerEvent{0, TunerUse::viewing, 5}}, {2, TunerEvent{0, TunerUse::free, std::nullopt}}, true},
        {"a change of a tuner by one of another tuner", {1, TunerEvent{0, TunerUse::viewing, 5}}, {2, TunerEvent{1, TunerUse::free, std::nullopt}}, false},
        {"a change of state of a device by one of the same device", {1, DeviceEvent{DeviceChange::state, 0, DeviceState::tuning}}, {2, DeviceEvent{DeviceChange::state, 0, DeviceState::locked}}, true},
        {"the count of events lost by another", {1, LaggedEvent{3}}, {2, LaggedEvent{4}}, false},
        {"the end of the subscription by another", {1, EndedEvent{}}, {2, EndedEvent{}}, false},
    };
    std::set<std::size_t> covered;
    for (const auto& row : rows) {
        INFO(row.what);
        CHECK(SessionEventPolicy::replaces(row.older, row.newer) == row.replaces);
        covered.insert(row.older.body.index());
    }
    CHECK(covered.size() == std::variant_size_v<EventBody>);
}

TEST_CASE("The events a queue makes itself carry the number, the count and the reason they are given", "[events][policy]")
{
    const auto lost = SessionEventPolicy::missed(5, 9);
    CHECK(lost.sequence == 9);
    CHECK(SessionEventPolicy::missed_count(lost) == std::optional<std::uint64_t>{5});
    CHECK_FALSE(SessionEventPolicy::missed_count(Event{1, ScanEvent{}}).has_value());
    CHECK_FALSE(SessionEventPolicy::missed_count(Event{1, EndedEvent{}}).has_value());

    const auto last = SessionEventPolicy::ended(12);
    CHECK(last.sequence == 12);
    REQUIRE(std::holds_alternative<EndedEvent>(last.body));
    CHECK(std::get<EndedEvent>(last.body).reason == EndReason::session_closed);

    Event stamped{1, LineupEvent{}};
    SessionEventPolicy::stamp(stamped, 77);
    CHECK(stamped.sequence == 77);
}