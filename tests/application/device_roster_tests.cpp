#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <initializer_list>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

#include "application/device_roster.hpp"
#include "application/device_source.hpp"

using namespace qvn::application;

namespace {

/// @brief Makes a device.
/// @param name The name.
/// @param detail The detail.
/// @param vendor The vendor identifier, or none.
/// @return The device.
TunerDevice device(std::string name, std::string detail = {}, std::optional<std::uint16_t> vendor = std::nullopt)
{
    TunerDevice made{std::move(name), std::move(detail), {}};
    made.vendor_id = vendor;
    return made;
}

/// @brief Makes devices of the names given.
/// @param names The names.
/// @return The devices.
std::vector<TunerDevice> named(std::initializer_list<std::string> names)
{
    std::vector<TunerDevice> listed;
    for (const std::string& name : names) { listed.push_back(device(name)); }
    return listed;
}

/// @brief Writes the entries of a roster as their names, each followed by `+` when present and `-` when gone.
/// @param entries The entries.
/// @return The names.
std::vector<std::string> names_of(const std::vector<DeviceRoster::Entry>& entries)
{
    std::vector<std::string> names;
    for (const auto& entry : entries) { names.push_back(entry.device.name + (entry.present ? "+" : "-")); }
    return names;
}

} // namespace

TEST_CASE("Every roster scenario of the shared cases keeps the positions it states", "[roster][contract]")
{
    std::ifstream file(QVN_CONTRACT_DIR "/tunerCases.json");
    const auto shared = nlohmann::json::parse(file).at("deviceRoster");
    bool replayed = false;
    for (const auto& scenario : shared) {
        if (scenario.contains("limitSteps")) {
            INFO(scenario.at("name").get<std::string>());
            const auto limit = scenario.at("limit").get<std::size_t>();
            CHECK(limit == DeviceRoster::most);
            DeviceRoster roster;
            std::vector<std::string> originals;
            for (std::size_t index = 0; index < limit; ++index) { originals.push_back("D" + std::to_string(index)); }
            std::vector<TunerDevice> all;
            for (const auto& name : originals) { all.push_back(device(name)); }
            (void)roster.merge(all);
            for (const auto& step : scenario.at("limitSteps")) {
                const auto gone = step.at("gone").get<std::vector<std::size_t>>();
                std::vector<TunerDevice> listed;
                for (std::size_t index = 0; index < originals.size(); ++index) {
                    if (std::ranges::find(gone, index) == gone.end()) { listed.push_back(device(originals[index])); }
                }
                for (const auto& name : step.value("added", std::vector<std::string>{})) { listed.push_back(device(name)); }
                (void)roster.merge(listed);
                const auto entries = roster.entries();
                CHECK(entries.size() == limit);
                for (const auto& [name, position] : step.value("takes", nlohmann::json::object()).items()) {
                    REQUIRE(position.get<std::size_t>() < entries.size());
                    CHECK(entries[position.get<std::size_t>()].device.name == name);
                    CHECK(entries[position.get<std::size_t>()].present);
                }
                for (const auto& name : step.value("refused", std::vector<std::string>{})) {
                    CHECK(std::ranges::none_of(entries, [&](const DeviceRoster::Entry& entry) { return entry.device.name == name; }));
                }
            }
            replayed = true;
            continue;
        }
        if (!scenario.contains("steps")) { continue; }
        INFO(scenario.at("name").get<std::string>());
        DeviceRoster roster;
        for (const auto& step : scenario.at("steps")) {
            std::vector<TunerDevice> listed;
            for (const std::string& name : step.at("listed").get<std::vector<std::string>>()) { listed.push_back(device(name)); }
            (void)roster.merge(listed);
            const auto entries = roster.entries();
            const auto& expected = step.at("expected");
            REQUIRE(entries.size() == expected.size());
            for (std::size_t at = 0; at < entries.size(); ++at) {
                CHECK(entries[at].device.name == expected[at][0].get<std::string>());
                CHECK(entries[at].present == (expected[at][1].get<std::string>() == "ready"));
            }
        }
        replayed = true;
    }
    CHECK(replayed);
}

TEST_CASE("A device that goes and comes back takes the position it had", "[roster]")
{
    DeviceRoster roster;
    (void)roster.merge(named({"A", "B"}));
    const auto gone = roster.merge(named({"B"}));
    REQUIRE(gone.size() == 1);
    CHECK(gone[0].change == DeviceRoster::Change::removed);
    CHECK(gone[0].ordinal == 0);
    CHECK_FALSE(roster.entries()[0].present);
    const auto back = roster.merge(named({"B", "A"}));
    REQUIRE(back.size() == 1);
    CHECK(back[0].change == DeviceRoster::Change::added);
    CHECK(back[0].ordinal == 0);
    CHECK(roster.entries()[0].present);
    CHECK(roster.ordinal_of(0) == 1);
    CHECK(roster.ordinal_of(1) == 0);
}

TEST_CASE("A listing that changes nothing reports nothing", "[roster]")
{
    DeviceRoster roster;
    CHECK(roster.merge(named({"A", "B"})).size() == 2);
    CHECK(roster.merge(named({"A", "B"})).empty());
    CHECK(roster.merge(named({"B", "A"})).empty());
    CHECK(roster.ordinal_of(0) == 1);
}

TEST_CASE("Removals come first and additions follow in the order of their positions", "[roster]")
{
    DeviceRoster roster;
    (void)roster.merge(named({"A", "B", "C"}));
    const auto changes = roster.merge(named({"D", "B", "E"}));
    REQUIRE(changes.size() == 4);
    CHECK(changes[0].change == DeviceRoster::Change::removed);
    CHECK(changes[0].ordinal == 0);
    CHECK(changes[1].change == DeviceRoster::Change::removed);
    CHECK(changes[1].ordinal == 2);
    CHECK(changes[2].change == DeviceRoster::Change::added);
    CHECK(changes[3].change == DeviceRoster::Change::added);
    CHECK(names_of(roster.entries()) == std::vector<std::string>{"A-", "B+", "C-", "D+", "E+"});
}

TEST_CASE("Two units that look alike keep their order, and the one listed first keeps the first position", "[roster]")
{
    DeviceRoster roster;
    (void)roster.merge(named({"Twin", "Twin"}));
    (void)roster.merge(named({"Twin"}));
    CHECK(names_of(roster.entries()) == std::vector<std::string>{"Twin+", "Twin-"});
    const auto back = roster.merge(named({"Twin", "Twin"}));
    REQUIRE(back.size() == 1);
    CHECK(back[0].ordinal == 1);
}

TEST_CASE("The name, the detail and the identifiers each tell devices apart", "[roster]")
{
    DeviceRoster roster;
    std::vector<TunerDevice> listed{device("A", "x", 0x2040), device("A", "y", 0x2040), device("A", "x", 0x2041), device("A", "x")};
    CHECK(roster.merge(listed).size() == 4);
    CHECK(roster.entries().size() == 4);
    CHECK(roster.merge(listed).empty());
}

TEST_CASE("A device listed again refreshes what the machine says of it", "[roster]")
{
    DeviceRoster roster;
    auto first = device("A");
    first.systems = {"DVB-T"};
    (void)roster.merge(std::vector<TunerDevice>{first});
    first.systems = {"DVB-T", "DVB-T2"};
    first.link = DeviceLink::usb;
    (void)roster.merge(std::vector<TunerDevice>{first});
    const auto entries = roster.entries();
    REQUIRE(entries.size() == 1);
    CHECK(entries[0].device.systems.size() == 2);
    CHECK(entries[0].device.link == DeviceLink::usb);
}

TEST_CASE("Past the limit a new device takes the position of the one gone longest, and none gone means none kept", "[roster]")
{
    DeviceRoster roster;
    std::vector<TunerDevice> all;
    for (std::size_t index = 0; index < DeviceRoster::most; ++index) { all.push_back(device("D" + std::to_string(index))); }
    (void)roster.merge(all);
    REQUIRE(roster.entries().size() == DeviceRoster::most);

    auto without = [&](std::initializer_list<std::size_t> gone) {
        std::vector<TunerDevice> listed;
        for (std::size_t index = 0; index < all.size(); ++index) {
            if (std::ranges::find(gone, index) == gone.end()) { listed.push_back(all[index]); }
        }
        return listed;
    };
    (void)roster.merge(without({3}));
    auto listed = without({3, 7});
    (void)roster.merge(listed);
    listed.push_back(device("New"));
    const auto first = roster.merge(listed);
    REQUIRE(first.size() == 1);
    CHECK(first[0].ordinal == 3);
    CHECK(roster.entries()[3].device.name == "New");
    CHECK_FALSE(roster.entries()[7].present);

    listed.push_back(device("Next"));
    const auto second = roster.merge(listed);
    REQUIRE(second.size() == 1);
    CHECK(second[0].ordinal == 7);

    listed.push_back(device("Nowhere"));
    const auto third = roster.merge(listed);
    CHECK(third.empty());
    CHECK(roster.entries().size() == DeviceRoster::most);
    CHECK_FALSE(roster.ordinal_of(listed.size() - 1).has_value());
    CHECK(roster.ordinal_of(0) == 0);
}

TEST_CASE("An empty listing removes every device and a position past the listing has no place", "[roster]")
{
    DeviceRoster roster;
    (void)roster.merge(named({"A", "B"}));
    CHECK(roster.merge({}).size() == 2);
    CHECK_FALSE(roster.ordinal_of(0).has_value());
    CHECK(names_of(roster.entries()) == std::vector<std::string>{"A-", "B-"});
}

TEST_CASE("Merges and reads from several threads leave one roster that holds each device once", "[roster]")
{
    DeviceRoster roster;
    std::vector<std::vector<DeviceRoster::Update>> returned(4);
    std::atomic<bool> outside{false};
    std::vector<std::thread> threads;
    for (int worker = 0; worker < 4; ++worker) {
        threads.emplace_back([&, worker] {
            for (int round = 0; round < 200; ++round) {
                auto listed = named({"A", "B", "C", "D"});
                if ((round + worker) % 3 == 0) { listed.erase(listed.begin() + (worker % 4)); }
                for (const auto& update : roster.merge(listed)) { returned[static_cast<std::size_t>(worker)].push_back(update); }
                (void)roster.entries();
                if (const auto place = roster.ordinal_of(0); place.has_value() && *place >= 4) { outside = true; }
            }
        });
    }
    for (auto& thread : threads) { thread.join(); }
    const auto entries = roster.entries();
    CHECK(entries.size() == 4);
    CHECK_FALSE(outside.load());
    // Added less removed is one for a position that stands.
    for (std::size_t ordinal = 0; ordinal < entries.size(); ++ordinal) {
        INFO(ordinal);
        long standing = 0;
        for (const auto& worker : returned) {
            for (const auto& update : worker) {
                REQUIRE(update.ordinal < 4);
                if (update.ordinal == ordinal) { standing += update.change == DeviceRoster::Change::added ? 1 : -1; }
            }
        }
        CHECK(standing == (entries[ordinal].present ? 1 : 0));
    }
    for (const auto& entry : entries) {
        CHECK(std::ranges::count_if(entries, [&](const auto& other) { return other.device.name == entry.device.name; }) == 1);
    }
}

TEST_CASE("A source names a device by position, by name without regard to case, or as the first when empty", "[roster][source]")
{
    const std::vector<TunerDevice> listed{device("Alpha"), device("Beta")};
    CHECK(DeviceSource::position_in(listed, ":0") == 0);
    CHECK(DeviceSource::position_in(listed, ":1") == 1);
    CHECK_FALSE(DeviceSource::position_in(listed, ":2").has_value());
    CHECK_FALSE(DeviceSource::position_in(listed, ":").has_value());
    CHECK_FALSE(DeviceSource::position_in(listed, ":1x").has_value());
    CHECK_FALSE(DeviceSource::position_in(listed, ":-1").has_value());
    CHECK(DeviceSource::position_in(listed, "BETA") == 1);
    CHECK_FALSE(DeviceSource::position_in(listed, "Gamma").has_value());
    CHECK(DeviceSource::position_in(listed, "") == 0);
    CHECK_FALSE(DeviceSource::position_in({}, "").has_value());
}

TEST_CASE("An identity tells two units that look alike apart wherever they are listed", "[roster][identity]")
{
    DeviceRoster roster;
    auto first = device("Stick");
    first.identity = "usb:0bda:2838:SER1";
    auto second = device("Stick");
    second.identity = "usb:0bda:2838:SER2";
    (void)roster.merge(std::vector<TunerDevice>{first, second});
    // Listed in the other order, identities keep positions.
    CHECK(roster.merge(std::vector<TunerDevice>{second, first}).empty());
    CHECK(roster.ordinal_of(0) == 1);
    CHECK(roster.ordinal_of(1) == 0);
    // Only the second is listed: the first goes.
    const auto changes = roster.merge(std::vector<TunerDevice>{second});
    REQUIRE(changes.size() == 1);
    CHECK(changes[0].ordinal == 0);
    CHECK(roster.entries()[1].present);
}

TEST_CASE("A unit that is renamed is the same unit while its identity is the same", "[roster][identity]")
{
    DeviceRoster roster;
    auto before = device("Old name", "x");
    before.identity = "usb:1-2";
    auto after = device("New name", "y");
    after.identity = "usb:1-2";
    (void)roster.merge(std::vector<TunerDevice>{before});
    CHECK(roster.merge(std::vector<TunerDevice>{after}).empty());
    CHECK(roster.entries().size() == 1);
    CHECK(roster.entries()[0].device.name == "New name");
}

TEST_CASE("A listing with no identity falls back on the name, the detail and the identifiers, and the roster keeps what it learned", "[roster][identity]")
{
    DeviceRoster roster;
    auto known = device("Stick");
    known.identity = "usb:0bda:2838:SER1";
    (void)roster.merge(std::vector<TunerDevice>{known});
    CHECK(roster.merge(std::vector<TunerDevice>{device("Stick")}).empty());
    CHECK(roster.entries().size() == 1);
    CHECK(roster.entries()[0].device.identity == "usb:0bda:2838:SER1");
}

TEST_CASE("Two units that report one identity keep a position each, in the order they were listed, and come back to it", "[roster][identity][duplicate]")
{
    DeviceRoster roster;
    auto first = device("Stick A");
    first.identity = "usb:0bda:2838:SER1";
    auto second = device("Stick B");
    second.identity = "usb:0bda:2838:SER1";

    const auto both = roster.merge(std::vector<TunerDevice>{first, second});
    REQUIRE(both.size() == 2);
    CHECK(roster.entries().size() == 2);
    CHECK(roster.ordinal_of(0) == 0);
    CHECK(roster.ordinal_of(1) == 1);

    // The one still listed takes the first place.
    const auto alone = roster.merge(std::vector<TunerDevice>{second});
    REQUIRE(alone.size() == 1);
    CHECK(alone[0].change == DeviceRoster::Change::removed);
    CHECK(alone[0].ordinal == 1);
    CHECK(roster.ordinal_of(0) == 0);
    CHECK(roster.entries()[0].device.name == "Stick B");
    CHECK_FALSE(roster.entries()[1].present);

    const auto back = roster.merge(std::vector<TunerDevice>{first, second});
    REQUIRE(back.size() == 1);
    CHECK(back[0].change == DeviceRoster::Change::added);
    CHECK(back[0].ordinal == 1);
    CHECK(roster.entries().size() == 2);
    CHECK(names_of(roster.entries()) == std::vector<std::string>{"Stick A+", "Stick B+"});
}
