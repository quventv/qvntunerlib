#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <fstream>
#include <initializer_list>
#include <latch>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <catch2/benchmark/catch_benchmark.hpp>
#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

#include "../support/allocation_counter.hpp"
#include "../support/recording_diagnostics.hpp"
#include "application/component_filter.hpp"
#include "synthetic_service.hpp"

using namespace qvn::application;
using namespace qvn::testing::synthetic;

namespace {

/// @brief A filter that keeps every packet.
class PassThrough final : public ServiceFilter {
public:
    /// @inheritdoc
    void filter(std::span<const std::uint8_t> packets, std::vector<std::uint8_t>& kept) override { kept.insert(kept.end(), packets.begin(), packets.end()); }
};

/// @brief Reads a source of the shared file of cases.
/// @param json The source.
/// @return The source.
Source source_of(const nlohmann::json& json)
{
    Source source;
    source.clock = json.at("pcr").get<std::uint16_t>();
    for (const auto& entry : json.at("components")) {
        source.components.push_back({entry.at("pid").get<std::uint16_t>(), entry.at("kind").get<std::string>(), entry.value("language", std::string())});
    }
    return source;
}

/// @brief Reads the picks of a selection.
/// @param text The selection; empty for every component.
/// @return The picks.
ComponentPicks picks_of(const std::string& text)
{
    if (text.empty()) { return {}; }
    const auto picks = ComponentPicks::parse(text);
    REQUIRE(picks);
    return *picks;
}

/// @brief Reads the shared file of cases.
/// @return The cases.
nlohmann::json cases()
{
    std::ifstream file(QVN_CONTRACT_DIR "/componentCases.json");
    return nlohmann::json::parse(file);
}

/// @brief Feeds a stream to a filter.
/// @param filter The filter.
/// @param stream The packets.
/// @return The packets the filter kept.
std::vector<std::uint8_t> run(ComponentFilter& filter, const std::vector<std::uint8_t>& stream)
{
    std::vector<std::uint8_t> kept;
    filter.filter(stream, kept);
    return kept;
}

} // namespace

TEST_CASE("The filter keeps the components of every case of the shared file and names only them in the map", "[component][contract]")
{
    const auto all = cases();
    const auto source = source_of(all.at("source"));
    const auto stream = stream_of(source);
    for (const auto& entry : all.at("filter")) {
        INFO(entry.at("name").get<std::string>());
        ComponentFilter filter(std::make_unique<PassThrough>(), picks_of(entry.at("selection").get<std::string>()));
        const auto out = run(filter, stream);
        const auto kept = entry.at("kept").get<std::vector<std::uint16_t>>();
        const auto pids = pids_of(out);
        for (const auto& component : source.components) {
            const bool expected = std::ranges::find(kept, component.pid) != kept.end();
            const bool clock_only = component.pid == source.clock && entry.at("clockOnly").get<bool>();
            CHECK(pids.count(component.pid) == (expected || clock_only ? 1U : 0U));
        }
        if (entry.at("selection").get<std::string>().empty()) { continue; }
        const auto map = map_of(out);
        REQUIRE(map.found);
        CHECK(map.crc_ok);
        CHECK(map.clock == source.clock);
        CHECK(map.pids == kept);
        std::vector<std::uint16_t> listed;
        for (const auto& component : filter.listed()) { listed.push_back(component.pid); }
        CHECK(listed == kept);
    }
}

TEST_CASE("A clock that is not kept is reduced to the adaptation field with the clock and no payload", "[component][contract]")
{
    const auto source = source_of(cases().at("source"));
    ComponentFilter filter(std::make_unique<PassThrough>(), picks_of("audio:ita"));
    const auto out = run(filter, stream_of(source));
    bool found = false;
    for (std::size_t at = 0; at + packet_size <= out.size(); at += packet_size) {
        if (pid_of(&out[at]) != source.clock) { continue; }
        found = true;
        CHECK(((out[at + 3] >> 4) & 0x3) == 0x2);
        CHECK((out[at + 5] & 0x10) != 0);
        for (int i = 6; i < 12; ++i) { CHECK(out[at + static_cast<std::size_t>(i)] == i); }
        CHECK(out[at + 4] == packet_size - 5);
    }
    CHECK(found);
}

TEST_CASE("The version of the map changes when the components it names change and stays when the source map only changes its version", "[component][contract]")
{
    const auto all = cases();
    const auto change = all.at("mapChange");
    const auto before = source_of(change.at("before"));
    const auto after = source_of(change.at("after"));
    ComponentFilter filter(std::make_unique<PassThrough>(), picks_of(change.at("selection").get<std::string>()));
    const auto first = map_of(run(filter, stream_of(before, Build{.version = 0, .first_counter = 0})));
    REQUIRE(first.found);
    std::vector<std::uint16_t> listed;
    for (const auto& component : filter.listed()) { listed.push_back(component.pid); }
    CHECK(listed == change.at("listedBefore").get<std::vector<std::uint16_t>>());

    const auto same = map_of(run(filter, stream_of(before, Build{.version = 3, .first_counter = 1})));
    CHECK(same.version == first.version);

    const auto moved = map_of(run(filter, stream_of(after, Build{.version = 4, .first_counter = 2})));
    REQUIRE(moved.found);
    CHECK(moved.version == ((first.version + 1) & 0x1F));
    CHECK(moved.crc_ok);
    listed.clear();
    for (const auto& component : filter.listed()) { listed.push_back(component.pid); }
    CHECK(listed == change.at("listedAfter").get<std::vector<std::uint16_t>>());
    CHECK(moved.clock == after.clock);
}

TEST_CASE("A map that spans several packets is read and written whole", "[component]")
{
    Source big;
    big.clock = 0x100;
    for (std::uint16_t pid = 0x100; pid < 0x100 + 40; ++pid) { big.components.push_back({pid, pid == 0x100 ? "video" : "audio", "ita"}); }
    ComponentFilter filter(std::make_unique<PassThrough>(), picks_of("video,audio@0x0120"));
    const auto map = map_of(run(filter, stream_of(big)));
    REQUIRE(map.found);
    CHECK(map.crc_ok);
    CHECK(map.pids == std::vector<std::uint16_t>{0x100, 0x120});
    ComponentFilter everything(std::make_unique<PassThrough>(), ComponentPicks{});
    run(everything, stream_of(big));
    CHECK(everything.listed().size() == 40);
}

TEST_CASE("Before the map is read nothing but the tables passes, and a packet cut short or out of sync is ignored", "[component]")
{
    ComponentFilter filter(std::make_unique<PassThrough>(), picks_of("video"));
    std::vector<std::uint8_t> early(packet_size, 0xAA);
    early[0] = 0x47;
    early[1] = 0x01;
    early[2] = 0x00;
    early[3] = 0x10;
    CHECK(run(filter, early).empty());
    std::vector<std::uint8_t> broken(packet_size, 0x00);
    CHECK(run(filter, broken).empty());
    std::vector<std::uint8_t> half(100, 0x47);
    CHECK(run(filter, half).empty());
    CHECK(filter.listed().empty());
}

TEST_CASE("Listing the components while another thread feeds the filter is safe", "[component][race]")
{
    const auto source = source_of(cases().at("source"));
    const auto stream = stream_of(source);
    ComponentFilter filter(std::make_unique<PassThrough>(), picks_of("audio:ita"));
    std::atomic<bool> stop{false};
    std::atomic<int> fed{0};
    std::thread feeder([&] {
        std::vector<std::uint8_t> kept;
        while (!stop.load()) {
            kept.clear();
            filter.filter(stream, kept);
            ++fed;
        }
    });
    std::size_t largest = 0;
    // Read until the feeder has fed the filter three times.
    for (int round = 0; round < 2000 || fed.load() < 3; ++round) { largest = (std::max)(largest, filter.listed().size()); }
    stop = true;
    feeder.join();
    CHECK(largest <= 1);
    CHECK(filter.listed().size() == 1);
}

namespace {

/// @brief Finds the first packet of the map.
/// @param stream The packets.
/// @return The offset of its first byte.
std::size_t map_packet(const std::vector<std::uint8_t>& stream)
{
    for (std::size_t at = 0; at + packet_size <= stream.size(); at += packet_size) {
        if (pid_of(&stream[at]) == map_pid) { return at; }
    }
    FAIL("The stream has no map.");
    return 0;
}

/// @brief Counts the warnings a diagnostics port took.
/// @param diagnostics The port.
/// @return The count.
std::size_t warnings_of(const qvn::testing::RecordingDiagnostics& diagnostics)
{
    std::size_t count = 0;
    for (const auto& line : diagnostics.lines()) { count += line.level == DiagnosticLevel::warning ? 1 : 0; }
    return count;
}

} // namespace

TEST_CASE("A map that fails its checksum is dropped and warned about, never given a good checksum", "[component][hostile]")
{
    const auto source = source_of(cases().at("source"));
    auto stream = stream_of(source);
    stream[map_packet(stream) + 20] ^= 0x01;
    const auto diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();
    ComponentFilter filter(std::make_unique<PassThrough>(), picks_of("audio:ita"), diagnostics);
    const auto out = run(filter, stream);
    CHECK_FALSE(map_of(out).found);
    CHECK(filter.listed().empty());
    CHECK(pids_of(out).count(257) == 0);
    CHECK(warnings_of(*diagnostics) == 1);
}

TEST_CASE("A map whose length contradicts its table is dropped and warned about", "[component][hostile]")
{
    const auto source = source_of(cases().at("source"));
    auto stream = stream_of(source);
    const auto at = map_packet(stream);
    stream[at + 6] = static_cast<std::uint8_t>((stream[at + 6] & 0xF0) | 0x0F);
    stream[at + 7] = 0xFF;
    const auto diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();
    ComponentFilter filter(std::make_unique<PassThrough>(), picks_of("video"), diagnostics);
    const auto out = run(filter, stream);
    CHECK_FALSE(map_of(out).found);
    CHECK(filter.listed().empty());
    CHECK(warnings_of(*diagnostics) == 1);
}

TEST_CASE("A map cut short by the start of a new one is replaced by the new one", "[component][hostile]")
{
    Source big;
    big.clock = 0x100;
    for (std::uint16_t pid = 0x100; pid < 0x100 + 40; ++pid) { big.components.push_back({pid, pid == 0x100 ? "video" : "audio", "ita"}); }
    const auto whole = stream_of(big);
    const auto first = map_packet(whole);
    std::vector<std::uint8_t> torn(whole.begin(), whole.begin() + static_cast<std::ptrdiff_t>(first + packet_size));
    const auto good = stream_of(source_of(cases().at("source")), Build{.first_counter = 1});
    torn.insert(torn.end(), good.begin(), good.end());
    ComponentFilter filter(std::make_unique<PassThrough>(), picks_of("video"));
    const auto map = map_of(run(filter, torn));
    REQUIRE(map.found);
    CHECK(map.crc_ok);
    CHECK(map.pids == std::vector<std::uint16_t>{256});
}

TEST_CASE("The tail of a map without its head is ignored", "[component][hostile]")
{
    Source big;
    big.clock = 0x100;
    for (std::uint16_t pid = 0x100; pid < 0x100 + 40; ++pid) { big.components.push_back({pid, pid == 0x100 ? "video" : "audio", "ita"}); }
    const auto whole = stream_of(big);
    const auto first = map_packet(whole);
    std::vector<std::uint8_t> headless(whole.begin(), whole.begin() + static_cast<std::ptrdiff_t>(packet_size));
    headless.insert(headless.end(), whole.begin() + static_cast<std::ptrdiff_t>(first + packet_size), whole.end());
    ComponentFilter filter(std::make_unique<PassThrough>(), picks_of("video"));
    const auto out = run(filter, headless);
    CHECK_FALSE(map_of(out).found);
    CHECK(filter.listed().empty());
}

TEST_CASE("A good map is written at debug level and its change of kept components at info level", "[component]")
{
    const auto all = cases();
    const auto change = all.at("mapChange");
    const auto diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();
    ComponentFilter filter(std::make_unique<PassThrough>(), picks_of(change.at("selection").get<std::string>()), diagnostics);
    run(filter, stream_of(source_of(change.at("before"))));
    run(filter, stream_of(source_of(change.at("after")), Build{.first_counter = 1}));
    std::size_t debug = 0;
    std::size_t info = 0;
    for (const auto& line : diagnostics->lines()) {
        debug += line.level == DiagnosticLevel::debug ? 1 : 0;
        info += line.level == DiagnosticLevel::info ? 1 : 0;
    }
    CHECK(info == 1);
    CHECK(debug == 1);
    CHECK(warnings_of(*diagnostics) == 0);
}

TEST_CASE("Feeding the packets one at a time gives what feeding them together gives, over and over", "[component][property]")
{
    const auto source = source_of(cases().at("source"));
    const auto stream = stream_of(source);
    for (const auto* selection : {"", "audio:ita", "video,audio:eng", "subtitle,teletext,data", "audio:fra"}) {
        INFO(selection);
        ComponentFilter together(std::make_unique<PassThrough>(), picks_of(selection));
        ComponentFilter apart(std::make_unique<PassThrough>(), picks_of(selection));
        std::vector<std::uint8_t> one;
        std::vector<std::uint8_t> two;
        for (int round = 0; round < 3; ++round) {
            together.filter(stream, one);
            for (std::size_t at = 0; at < stream.size(); at += packet_size) {
                apart.filter(std::span<const std::uint8_t>(stream).subspan(at, packet_size), two);
            }
        }
        CHECK(one == two);
    }
}

TEST_CASE("Whatever bytes are damaged, the filter emits whole packets, never a map with a bad checksum and never a component the map does not name", "[component][hostile][property]")
{
    const auto source = source_of(cases().at("source"));
    const auto good = stream_of(source, Build{.first_counter = 1});
    std::mt19937_64 random(0xF1A7);
    std::set<std::uint16_t> known;
    for (const auto& component : source.components) { known.insert(component.pid); }
    for (int round = 0; round < 4000; ++round) {
        auto damaged = good;
        const auto flips = 1 + random() % 4;
        for (std::size_t flip = 0; flip < flips; ++flip) { damaged[random() % damaged.size()] ^= static_cast<std::uint8_t>(1 + random() % 255); }
        ComponentFilter filter(std::make_unique<PassThrough>(), picks_of(round % 2 == 0 ? "audio:ita" : "video,subtitle"));
        std::vector<std::uint8_t> out;
        filter.filter(damaged, out);
        filter.filter(good, out);
        REQUIRE(out.size() % packet_size == 0);
        for (std::size_t at = 0; at < out.size(); at += packet_size) { REQUIRE(out[at] == 0x47); }
        for (const auto& component : filter.listed()) { REQUIRE(known.contains(component.pid)); }
        for (std::size_t at = 0; at + packet_size <= out.size(); at += packet_size) {
            if (pid_of(&out[at]) != map_pid) { continue; }
            const std::vector<std::uint8_t> one(out.begin() + static_cast<std::ptrdiff_t>(at), out.begin() + static_cast<std::ptrdiff_t>(at + packet_size));
            const auto map = map_of(one);
            REQUIRE(map.found);
            REQUIRE(map.crc_ok);
        }
    }
}

TEST_CASE("A map that ends in the packet where the next one begins is read, and the next one with it", "[component][hostile]")
{
    Source big;
    big.clock = 0x100;
    for (std::uint16_t pid = 0x100; pid < 0x100 + 20; ++pid) { big.components.push_back({pid, pid == 0x100 ? "video" : "audio", "ita"}); }
    const auto first = stream_of(big);
    const auto small = stream_of(source_of(cases().at("source")), Build{.version = 1});
    const auto at = map_packet(first);
    const auto total = 3 + static_cast<std::size_t>(((first[at + 6] & 0x0F) << 8) | first[at + 7]);
    constexpr std::size_t first_payload = packet_size - 5;
    REQUIRE(total > first_payload);
    const auto tail = total - first_payload;
    const auto second_at = map_packet(small);
    const auto second_total = 3 + static_cast<std::size_t>(((small[second_at + 6] & 0x0F) << 8) | small[second_at + 7]);
    REQUIRE(1 + tail + second_total <= packet_size - 4);

    // One map ends where the next begins.
    std::vector<std::uint8_t> shared(first.begin(), first.begin() + static_cast<std::ptrdiff_t>(at + packet_size));
    std::array<std::uint8_t, packet_size> packet;
    packet.fill(0xFF);
    packet[0] = 0x47;
    packet[1] = static_cast<std::uint8_t>(0x40 | (map_pid >> 8));
    packet[2] = static_cast<std::uint8_t>(map_pid);
    packet[3] = 0x11;
    packet[4] = static_cast<std::uint8_t>(tail);
    std::copy_n(first.begin() + static_cast<std::ptrdiff_t>(at + packet_size + 4), tail, packet.begin() + 5);
    std::copy_n(small.begin() + static_cast<std::ptrdiff_t>(second_at + 5), second_total, packet.begin() + 5 + static_cast<std::ptrdiff_t>(tail));
    shared.insert(shared.end(), packet.begin(), packet.end());

    const auto diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();
    ComponentFilter filter(std::make_unique<PassThrough>(), picks_of("audio:ita"), diagnostics);
    const auto out = run(filter, shared);
    CHECK(warnings_of(*diagnostics) == 0);
    std::vector<std::uint16_t> listed;
    for (const auto& component : filter.listed()) { listed.push_back(component.pid); }
    CHECK(listed == std::vector<std::uint16_t>{257});
    CHECK(map_of(out).crc_ok);
    CHECK(map_of(out).pids.size() == 19);
}

TEST_CASE("A pointer field that leaves the packet, in the table of programmes or in the map, is refused whatever its value", "[component][hostile]")
{
    const auto source = source_of(cases().at("source"));
    const auto good = stream_of(source);
    for (unsigned pointer = 0; pointer < 256; ++pointer) {
        for (const std::size_t packet : {std::size_t{0}, map_packet(good)}) {
            auto damaged = good;
            damaged[packet + 4] = static_cast<std::uint8_t>(pointer);
            ComponentFilter filter(std::make_unique<PassThrough>(), picks_of("audio:ita"));
            std::vector<std::uint8_t> out;
            filter.filter(damaged, out);
            REQUIRE(out.size() % packet_size == 0);
        }
    }
}

TEST_CASE("A packet flagged as an error and a packet lost inside a map drop the map in progress, and a map that is not yet current is not applied", "[component][hostile]")
{
    Source big;
    big.clock = 0x100;
    for (std::uint16_t pid = 0x100; pid < 0x100 + 40; ++pid) { big.components.push_back({pid, pid == 0x100 ? "video" : "audio", "ita"}); }
    const auto whole = stream_of(big);
    const auto first = map_packet(whole);

    auto flagged = whole;
    flagged[first + packet_size + 1] |= 0x80;
    const auto diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();
    ComponentFilter errored(std::make_unique<PassThrough>(), picks_of("video"), diagnostics);
    CHECK_FALSE(map_of(run(errored, flagged)).found);
    CHECK(warnings_of(*diagnostics) == 1);

    auto lost = whole;
    lost[first + packet_size + 3] = static_cast<std::uint8_t>((lost[first + packet_size + 3] & 0xF0) | 0x05);
    const auto other = std::make_shared<qvn::testing::RecordingDiagnostics>();
    ComponentFilter jumped(std::make_unique<PassThrough>(), picks_of("video"), other);
    CHECK_FALSE(map_of(run(jumped, lost)).found);
    CHECK(warnings_of(*other) == 1);

    const auto next = stream_of(source_of(cases().at("source")), Build{.current_next = false});
    ComponentFilter waiting(std::make_unique<PassThrough>(), picks_of("video"));
    CHECK_FALSE(map_of(run(waiting, next)).found);
    CHECK(waiting.listed().empty());
}

TEST_CASE("A component the map does not name is dropped, and a map that moves to another identifier starts again", "[component][hostile]")
{
    const auto source = source_of(cases().at("source"));
    ComponentFilter filter(std::make_unique<PassThrough>(), picks_of("audio:ita"));
    auto stream = stream_of(source);
    std::array<std::uint8_t, packet_size> stray;
    stray.fill(0xAA);
    stray[0] = 0x47;
    stray[1] = 0x03;
    stray[2] = 0x00;
    stray[3] = 0x10;
    stream.insert(stream.end(), stray.begin(), stray.end());
    const auto out = run(filter, stream);
    CHECK(pids_of(out).count(0x300) == 0);
    CHECK(pids_of(out).count(257) == 1);

    constexpr std::uint16_t moved = 0x1100;
    const auto after = run(filter, stream_of(source, Build{.first_counter = 1, .map = moved}));
    CHECK(pids_of(after).count(moved) >= 1);
    CHECK(pids_of(after).count(map_pid) == 0);
    CHECK(filter.listed().size() == 1);
}

TEST_CASE("A discontinuity the source announces on a clock that is not kept is still announced", "[component][hostile]")
{
    const auto source = source_of(cases().at("source"));
    auto stream = stream_of(source);
    for (std::size_t at = 0; at + packet_size <= stream.size(); at += packet_size) {
        if (pid_of(&stream[at]) == source.clock) { stream[at + 5] |= 0x80; }
    }
    ComponentFilter filter(std::make_unique<PassThrough>(), picks_of("audio:ita"));
    const auto out = run(filter, stream);
    bool seen = false;
    for (std::size_t at = 0; at + packet_size <= out.size(); at += packet_size) {
        if (pid_of(&out[at]) == source.clock) {
            seen = true;
            CHECK((out[at + 5] & 0x80) != 0);
            CHECK((out[at + 5] & 0x10) != 0);
        }
    }
    CHECK(seen);
}

TEST_CASE("Ten thousand packets of components that are dropped or kept make no allocation once the map is known", "[component][performance][isolated]")
{
    const auto source = source_of(cases().at("source"));
    ComponentFilter filter(std::make_unique<PassThrough>(), picks_of("audio:ita"));
    std::vector<std::uint8_t> out;
    run(filter, stream_of(source));
    std::vector<std::uint8_t> payload;
    for (const auto pid : {256, 257, 258, 259, 260, 261}) {
        std::array<std::uint8_t, packet_size> packet;
        packet.fill(0xAA);
        packet[0] = 0x47;
        packet[1] = static_cast<std::uint8_t>(pid >> 8);
        packet[2] = static_cast<std::uint8_t>(pid);
        packet[3] = 0x10;
        payload.insert(payload.end(), packet.begin(), packet.end());
    }
    out.reserve(payload.size());
    filter.filter(payload, out);
    out.clear();
    {
        const qvn::testing::AllocationCount counted;
        for (int round = 0; round < 10000 / 6; ++round) {
            out.clear();
            filter.filter(payload, out);
        }
        CHECK(counted.made() == 0);
    }
    CHECK(out.size() == packet_size);
}

namespace {

/// @brief Makes the packets of a table of programmes that lists the entries given, each a programme and its map identifier.
/// @param entries The programmes and their map identifiers.
/// @param counter The continuity counter of the first packet.
/// @param current The byte that says whether the table is current.
/// @param stray How many bytes of padding follow the entries.
/// @return The packets.
std::vector<std::uint8_t> programmes_with(std::initializer_list<std::pair<std::uint16_t, std::uint16_t>> entries, std::uint8_t counter = 0, std::uint8_t current = 0xC1,
    std::size_t stray = 0)
{
    std::vector<std::uint8_t> section{0x00, 0, 0, 0, 1, current, 0, 0};
    for (const auto& [programme, pid] : entries) {
        section.insert(section.end(), {static_cast<std::uint8_t>(programme >> 8), static_cast<std::uint8_t>(programme), static_cast<std::uint8_t>(0xE0 | (pid >> 8)),
            static_cast<std::uint8_t>(pid)});
    }
    section.insert(section.end(), stray, 0x55);
    std::vector<std::uint8_t> packets;
    packetise(packets, 0, section_with_crc(std::move(section)), counter);
    return packets;
}

/// @brief Makes a stream whose table of programmes is the one given.
/// @param stream The stream, whose first packet is its table of programmes.
/// @param programmes The packets of the table.
/// @return The stream with the table replaced.
std::vector<std::uint8_t> with_programmes(const std::vector<std::uint8_t>& stream, const std::vector<std::uint8_t>& programmes)
{
    std::vector<std::uint8_t> replaced = programmes;
    replaced.insert(replaced.end(), stream.begin() + static_cast<std::ptrdiff_t>(packet_size), stream.end());
    return replaced;
}

} // namespace

TEST_CASE("The table of programmes names the map: the network entry is skipped, the first programme is taken, and a damaged or not yet current table names none", "[component][hostile]")
{
    const auto stream = stream_of(source_of(cases().at("source")));
    const auto listed_after = [&](const std::vector<std::uint8_t>& programmes) {
        ComponentFilter filter(std::make_unique<PassThrough>(), picks_of("audio:ita"));
        const auto out = run(filter, with_programmes(stream, programmes));
        std::vector<std::uint16_t> pids;
        for (const auto& component : filter.listed()) { pids.push_back(component.pid); }
        CHECK((map_of(out).found == !pids.empty()));
        return pids;
    };

    CHECK(listed_after(programmes_with({{0, 0x0010}, {1, map_pid}})) == std::vector<std::uint16_t>{257});
    CHECK(listed_after(programmes_with({{0, 0x0010}})).empty());
    // The first programme listed is the one served.
    CHECK(listed_after(programmes_with({{2, 0x1200}, {1, map_pid}})).empty());
    CHECK(listed_after(programmes_with({}, 0, 0xC1, 3)).empty());
    CHECK(listed_after(programmes_with({{1, map_pid}}, 0, 0xC0)).empty());
    CHECK(listed_after(programmes_with({{1, map_pid}}, 0, 0xC1, 3)) == std::vector<std::uint16_t>{257});
}

TEST_CASE("A table of programmes that moves the map says so once, forgets what the old map listed, and says nothing when it repeats", "[component][hostile]")
{
    const auto source = source_of(cases().at("source"));
    const auto diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();
    ComponentFilter filter(std::make_unique<PassThrough>(), picks_of("audio:ita"), diagnostics);
    run(filter, stream_of(source));
    REQUIRE(filter.listed().size() == 1);

    run(filter, programmes_with({{1, 0x1100}}, 1));
    CHECK(filter.listed().empty());
    CHECK(diagnostics->count(DiagnosticLevel::info, "component_filter.map_moved") == 1);
    run(filter, programmes_with({{1, 0x1100}}, 2));
    CHECK(diagnostics->count(DiagnosticLevel::info, "component_filter.map_moved") == 1);
    run(filter, programmes_with({{1, map_pid}}, 3));
    CHECK(diagnostics->count(DiagnosticLevel::info, "component_filter.map_moved") == 2);
    CHECK(warnings_of(*diagnostics) == 0);
}

TEST_CASE("A selection that finds nothing still writes a map, which names no component, and keeps only the clock of the stream", "[component]")
{
    const auto source = source_of(cases().at("source"));
    ComponentFilter filter(std::make_unique<PassThrough>(), picks_of("audio:zzz"));
    const auto out = run(filter, stream_of(source));

    const auto map = map_of(out);
    REQUIRE(map.found);
    CHECK(map.crc_ok);
    CHECK(map.pids.empty());
    CHECK(map.clock == source.clock);
    CHECK(filter.listed().empty());
    for (const auto& component : source.components) {
        if (component.pid != source.clock) { CHECK(pids_of(out).count(component.pid) == 0); }
    }
}

TEST_CASE("A clock that the map does not list is the clock of the stream itself and passes whole", "[component]")
{
    Source source;
    source.clock = 0x200;
    source.components = {{0x100, "video", ""}, {0x101, "audio", "ita"}};
    auto stream = stream_of(source);
    std::array<std::uint8_t, packet_size> clock;
    clock.fill(0xAA);
    clock[0] = 0x47;
    clock[1] = 0x02;
    clock[2] = 0x00;
    clock[3] = 0x10;
    stream.insert(stream.end(), clock.begin(), clock.end());
    ComponentFilter filter(std::make_unique<PassThrough>(), picks_of("video"));

    const auto out = run(filter, stream);

    std::vector<std::uint8_t> kept;
    for (std::size_t at = 0; at + packet_size <= out.size(); at += packet_size) {
        if (pid_of(&out[at]) == 0x200) { kept.insert(kept.end(), out.begin() + static_cast<std::ptrdiff_t>(at), out.begin() + static_cast<std::ptrdiff_t>(at + packet_size)); }
    }
    CHECK(kept == std::vector<std::uint8_t>(clock.begin(), clock.end()));
    CHECK(pids_of(out).count(0x101) == 0);
}

// Hidden: run it with the tag [.benchmark].
TEST_CASE("The time of a packet through the filter, kept, dropped and passed whole", "[.benchmark][component]")
{
    const auto source = source_of(cases().at("source"));
    std::vector<std::uint8_t> payload;
    for (int round = 0; round < 1000; ++round) {
        for (const auto pid : {256, 257, 258, 259, 260, 261}) {
            std::array<std::uint8_t, packet_size> packet;
            packet.fill(0xAA);
            packet[0] = 0x47;
            packet[1] = static_cast<std::uint8_t>(pid >> 8);
            packet[2] = static_cast<std::uint8_t>(pid);
            packet[3] = 0x10;
            payload.insert(payload.end(), packet.begin(), packet.end());
        }
    }
    ComponentFilter selecting(std::make_unique<PassThrough>(), picks_of("audio:ita"));
    ComponentFilter passing(std::make_unique<PassThrough>(), picks_of(""));
    std::vector<std::uint8_t> out;
    run(selecting, stream_of(source));
    run(passing, stream_of(source));
    BENCHMARK("6000 packets, one of six kept") {
        out.clear();
        selecting.filter(payload, out);
        return out.size();
    };
    BENCHMARK("6000 packets, every one passed") {
        out.clear();
        passing.filter(payload, out);
        return out.size();
    };
}

namespace {

/// @brief Repeats the tables with the map moving between two sources, one damaged map among them.
/// @param before The first source.
/// @param after The second source.
/// @param rounds How many streams to make.
/// @return The streams.
std::vector<std::vector<std::uint8_t>> rotating_streams(const Source& before, const Source& after, std::size_t rounds)
{
    std::vector<std::vector<std::uint8_t>> streams;
    streams.reserve(rounds);
    for (std::size_t round = 0; round < rounds; ++round) {
        auto stream = stream_of(round % 2 == 0 ? before : after,
            Build{.version = static_cast<std::uint8_t>(round & 0x1F), .first_counter = static_cast<std::uint8_t>(round & 0x0F)});
        if (round % 50 == 25) { stream[map_packet(stream) + 20] ^= 0x01; }
        streams.push_back(std::move(stream));
    }
    return streams;
}

/// @brief Feeds streams to a filter, one after the other.
/// @param filter The filter.
/// @param streams The streams.
/// @return The packets the filter kept.
std::vector<std::uint8_t> feed_all(ComponentFilter& filter, const std::vector<std::vector<std::uint8_t>>& streams)
{
    std::vector<std::uint8_t> kept;
    for (const auto& stream : streams) { filter.filter(stream, kept); }
    return kept;
}

/// @brief Lists the identifiers of the components a filter lists.
/// @param filter The filter.
/// @return The identifiers.
std::vector<std::uint16_t> pids_listed(const ComponentFilter& filter)
{
    std::vector<std::uint16_t> pids;
    for (const auto& component : filter.listed()) { pids.push_back(component.pid); }
    return pids;
}

} // namespace

TEST_CASE("Four filters fed at once over the same streams, with one diagnostics and a reader each, write what one thread writes", "[component][race]")
{
    const auto all = cases();
    const auto change = all.at("mapChange");
    const auto before = source_of(change.at("before"));
    const auto after = source_of(change.at("after"));
    const auto widest = (std::max)(before.components.size(), after.components.size());
    const auto streams = rotating_streams(before, after, 300);
    const std::array<std::string, 4> selections{"audio:ita", "video,audio:ita", "subtitle,teletext,data", ""};

    std::array<std::vector<std::uint8_t>, 4> expected;
    std::array<std::vector<std::uint16_t>, 4> expected_listed;
    std::size_t expected_warnings = 0;
    for (std::size_t each = 0; each < selections.size(); ++each) {
        const auto diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();
        ComponentFilter alone(std::make_unique<PassThrough>(), picks_of(selections[each]), diagnostics);
        expected[each] = feed_all(alone, streams);
        expected_listed[each] = pids_listed(alone);
        expected_warnings += warnings_of(*diagnostics);
    }
    REQUIRE(expected_warnings > 0);

    const auto shared = std::make_shared<qvn::testing::RecordingDiagnostics>();
    std::vector<std::unique_ptr<ComponentFilter>> filters;
    for (const auto& selection : selections) { filters.push_back(std::make_unique<ComponentFilter>(std::make_unique<PassThrough>(), picks_of(selection), shared)); }
    std::array<std::vector<std::uint8_t>, 4> written;
    std::atomic<int> feeding{static_cast<int>(selections.size())};
    std::atomic<bool> readers_agree{true};
    std::latch start(static_cast<std::ptrdiff_t>(selections.size() * 2));
    {
        std::vector<std::jthread> threads;
        for (std::size_t each = 0; each < selections.size(); ++each) {
            threads.emplace_back([&, each] {
                start.arrive_and_wait();
                written[each] = feed_all(*filters[each], streams);
                feeding.fetch_sub(1);
            });
            threads.emplace_back([&, each] {
                start.arrive_and_wait();
                // A list never holds more than the source names.
                do {
                    if (filters[each]->listed().size() > widest) { readers_agree = false; }
                } while (feeding.load() > 0);
            });
        }
    }
    CHECK(readers_agree.load());
    for (std::size_t each = 0; each < selections.size(); ++each) {
        INFO(selections[each]);
        CHECK(written[each] == expected[each]);
        CHECK(pids_listed(*filters[each]) == expected_listed[each]);
    }
    CHECK(warnings_of(*shared) == expected_warnings);
    CHECK(shared->dropped() == 0);
}