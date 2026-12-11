#include <array>
#include <cstdint>
#include <fstream>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

#include "application/component_filter.hpp"

using namespace qvn::application;

namespace {

constexpr std::size_t packet_size = 188;
constexpr std::uint16_t map_pid = 0x1000;

class PassThrough final : public ServiceFilter {
public:
    void filter(std::span<const std::uint8_t> packets, std::vector<std::uint8_t>& kept) override { kept.insert(kept.end(), packets.begin(), packets.end()); }
};

std::uint32_t crc_of(const std::vector<std::uint8_t>& bytes)
{
    std::uint32_t crc = 0xFFFFFFFFU;
    for (const auto byte : bytes) {
        crc ^= static_cast<std::uint32_t>(byte) << 24;
        for (int bit = 0; bit < 8; ++bit) { crc = (crc << 1) ^ ((crc & 0x80000000U) != 0 ? 0x04C11DB7U : 0U); }
    }
    return crc;
}

struct Source {
    std::uint16_t clock = 0;
    struct Entry {
        std::uint16_t pid;
        std::string kind;
        std::string language;
    };
    std::vector<Entry> components;
};

Source source_of(const nlohmann::json& json)
{
    Source source;
    source.clock = json.at("pcr").get<std::uint16_t>();
    for (const auto& entry : json.at("components")) {
        source.components.push_back({entry.at("pid").get<std::uint16_t>(), entry.at("kind").get<std::string>(), entry.value("language", std::string())});
    }
    return source;
}

std::vector<std::uint8_t> descriptors_of(const Source::Entry& entry)
{
    if (entry.kind == "audio") { return {0x0A, 4, static_cast<std::uint8_t>(entry.language[0]), static_cast<std::uint8_t>(entry.language[1]), static_cast<std::uint8_t>(entry.language[2]), 0}; }
    if (entry.kind == "subtitle") { return {0x59, 8, static_cast<std::uint8_t>(entry.language[0]), static_cast<std::uint8_t>(entry.language[1]), static_cast<std::uint8_t>(entry.language[2]), 0x10, 0, 1, 0, 1}; }
    if (entry.kind == "teletext") { return {0x56, 5, static_cast<std::uint8_t>(entry.language[0]), static_cast<std::uint8_t>(entry.language[1]), static_cast<std::uint8_t>(entry.language[2]), 0x08, 0x00}; }
    return {};
}

std::uint8_t stream_type_of(const std::string& kind) { return kind == "video" ? 0x02 : kind == "audio" ? 0x04 : kind == "data" ? 0x0B : 0x06; }

void packetise(std::vector<std::uint8_t>& out, std::uint16_t pid, const std::vector<std::uint8_t>& payload, std::uint8_t& counter)
{
    bool first = true;
    for (std::size_t at = 0; at < payload.size(); at += packet_size - 4) {
        std::array<std::uint8_t, packet_size> packet;
        packet.fill(0xFF);
        packet[0] = 0x47;
        packet[1] = static_cast<std::uint8_t>((first ? 0x40 : 0) | (pid >> 8));
        packet[2] = static_cast<std::uint8_t>(pid);
        packet[3] = static_cast<std::uint8_t>(0x10 | (counter++ & 0x0F));
        std::copy_n(payload.begin() + static_cast<std::ptrdiff_t>(at), (std::min)(payload.size() - at, packet_size - 4), packet.begin() + 4);
        out.insert(out.end(), packet.begin(), packet.end());
        first = false;
    }
}

std::vector<std::uint8_t> section_with_crc(std::vector<std::uint8_t> section)
{
    const auto length = section.size() - 3 + 4;
    section[1] = static_cast<std::uint8_t>(0xB0 | (length >> 8));
    section[2] = static_cast<std::uint8_t>(length);
    const auto crc = crc_of(section);
    for (int shift = 24; shift >= 0; shift -= 8) { section.push_back(static_cast<std::uint8_t>(crc >> shift)); }
    std::vector<std::uint8_t> payload{0};
    payload.insert(payload.end(), section.begin(), section.end());
    return payload;
}

/// Builds the tables of a service and one packet with payload of each component, plus one with the clock on the clock pid.
std::vector<std::uint8_t> stream_of(const Source& source, std::uint8_t version = 0)
{
    std::vector<std::uint8_t> out;
    std::uint8_t pat_counter = 0;
    std::uint8_t map_counter = 0;
    packetise(out, 0, section_with_crc({0x00, 0, 0, 0, 1, 0xC1, 0, 0, 0, 1, static_cast<std::uint8_t>(0xE0 | (map_pid >> 8)), static_cast<std::uint8_t>(map_pid)}), pat_counter);
    std::vector<std::uint8_t> section{0x02, 0, 0, 0, 1, static_cast<std::uint8_t>(0xC1 | (version << 1)), 0, 0, static_cast<std::uint8_t>(0xE0 | (source.clock >> 8)),
        static_cast<std::uint8_t>(source.clock), 0xF0, 0};
    for (const auto& entry : source.components) {
        const auto descriptors = descriptors_of(entry);
        section.insert(section.end(), {stream_type_of(entry.kind), static_cast<std::uint8_t>(0xE0 | (entry.pid >> 8)), static_cast<std::uint8_t>(entry.pid),
            static_cast<std::uint8_t>(0xF0 | (descriptors.size() >> 8)), static_cast<std::uint8_t>(descriptors.size())});
        section.insert(section.end(), descriptors.begin(), descriptors.end());
    }
    packetise(out, map_pid, section_with_crc(std::move(section)), map_counter);
    for (const auto& entry : source.components) {
        std::array<std::uint8_t, packet_size> packet;
        packet.fill(0xAA);
        packet[0] = 0x47;
        packet[1] = static_cast<std::uint8_t>(entry.pid >> 8);
        packet[2] = static_cast<std::uint8_t>(entry.pid);
        if (entry.pid == source.clock) {
            packet[3] = 0x30;
            packet[4] = 7;
            packet[5] = 0x10;
            for (int i = 6; i < 12; ++i) { packet[i] = static_cast<std::uint8_t>(i); }
        } else {
            packet[3] = 0x10;
        }
        out.insert(out.end(), packet.begin(), packet.end());
    }
    return out;
}

std::uint16_t pid_of(const std::uint8_t* packet) { return static_cast<std::uint16_t>(((packet[1] & 0x1F) << 8) | packet[2]); }

std::multiset<std::uint16_t> pids_of(const std::vector<std::uint8_t>& stream)
{
    std::multiset<std::uint16_t> pids;
    for (std::size_t at = 0; at + packet_size <= stream.size(); at += packet_size) { pids.insert(pid_of(&stream[at])); }
    return pids;
}

/// The component pids the rewritten map names, and whether its checksum holds.
struct ReadMap {
    std::vector<std::uint16_t> pids;
    std::uint8_t version = 0;
    std::uint16_t clock = 0;
    bool crc_ok = false;
    bool found = false;
};

ReadMap map_of(const std::vector<std::uint8_t>& stream)
{
    ReadMap read;
    for (std::size_t at = 0; at + packet_size <= stream.size(); at += packet_size) {
        if (pid_of(&stream[at]) != map_pid) { continue; }
        const auto* section = &stream[at + 5];
        const auto length = static_cast<std::size_t>(((section[1] & 0x0F) << 8) | section[2]);
        std::vector<std::uint8_t> whole(section, section + 3 + length);
        read.found = true;
        read.version = static_cast<std::uint8_t>((section[5] >> 1) & 0x1F);
        read.clock = static_cast<std::uint16_t>(((section[8] & 0x1F) << 8) | section[9]);
        read.crc_ok = crc_of(whole) == 0;
        const auto info = static_cast<std::size_t>(((section[10] & 0x0F) << 8) | section[11]);
        for (std::size_t entry = 12 + info; entry + 5 <= whole.size() - 4;) {
            read.pids.push_back(static_cast<std::uint16_t>(((whole[entry + 1] & 0x1F) << 8) | whole[entry + 2]));
            entry += 5 + (((whole[entry + 3] & 0x0F) << 8) | whole[entry + 4]);
        }
        return read;
    }
    return read;
}

std::vector<ComponentPick> picks_of(const std::string& text)
{
    std::vector<ComponentPick> picks;
    std::size_t at = 0;
    while (!text.empty() && at <= text.size()) {
        const auto comma = text.find(',', at);
        auto entry = text.substr(at, comma == std::string::npos ? std::string::npos : comma - at);
        ComponentPick pick;
        if (const auto pid = entry.find('@'); pid != std::string::npos) {
            pick.pid = static_cast<std::uint16_t>(std::stoi(entry.substr(pid + 1)));
            entry.resize(pid);
        }
        if (const auto colon = entry.find(':'); colon != std::string::npos) {
            pick.language = entry.substr(colon + 1);
            entry.resize(colon);
        }
        pick.kind = entry == "video" ? ComponentClass::video : entry == "audio" ? ComponentClass::audio : entry == "subtitle" ? ComponentClass::subtitle
            : entry == "teletext" ? ComponentClass::teletext : ComponentClass::data;
        picks.push_back(pick);
        if (comma == std::string::npos) { break; }
        at = comma + 1;
    }
    return picks;
}

nlohmann::json cases()
{
    std::ifstream file(QVN_CONTRACT_DIR "/componentCases.json");
    return nlohmann::json::parse(file);
}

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
    const auto first = map_of(run(filter, stream_of(before, 0)));
    REQUIRE(first.found);
    std::vector<std::uint16_t> listed;
    for (const auto& component : filter.listed()) { listed.push_back(component.pid); }
    CHECK(listed == change.at("listedBefore").get<std::vector<std::uint16_t>>());

    const auto same = map_of(run(filter, stream_of(before, 3)));
    CHECK(same.version == first.version);

    const auto moved = map_of(run(filter, stream_of(after, 4)));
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
    ComponentFilter everything(std::make_unique<PassThrough>(), {});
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