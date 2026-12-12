#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

/// @file
/// @brief Builds the transport stream of one service of several components, to test what reads or filters a programme map.

namespace qvn::testing::synthetic {

inline constexpr std::size_t packet_size = 188;
inline constexpr std::uint16_t map_pid = 0x1000;
inline std::uint32_t crc_of(const std::vector<std::uint8_t>& bytes)
{
    std::uint32_t crc = 0xFFFFFFFFU;
    for (const auto byte : bytes) {
        crc ^= static_cast<std::uint32_t>(byte) << 24;
        for (int bit = 0; bit < 8; ++bit) { crc = (crc << 1) ^ ((crc & 0x80000000U) != 0 ? 0x04C11DB7U : 0U); }
    }
    return crc;
}

/// How one repetition of the tables is made: the version the map carries, the continuity counter its first packets start at, whether the
/// map is the current one, and the identifier it travels on.
struct Build {
    std::uint8_t version = 0;
    std::uint8_t first_counter = 0;
    bool current_next = true;
    std::uint16_t map = map_pid;
};

struct Source {
    std::uint16_t clock = 0;
    struct Entry {
        std::uint16_t pid;
        std::string kind;
        std::string language;
    };
    std::vector<Entry> components;
    // Stream types that replace those the kinds give, by pid.
    std::map<std::uint16_t, std::uint8_t> stream_types{};
    // Descriptors appended to those the kinds give, by pid.
    std::map<std::uint16_t, std::vector<std::uint8_t>> extra_descriptors{};
};

inline std::vector<std::uint8_t> descriptors_of(const Source::Entry& entry)
{
    if (entry.kind == "audio") { return {0x0A, 4, static_cast<std::uint8_t>(entry.language[0]), static_cast<std::uint8_t>(entry.language[1]), static_cast<std::uint8_t>(entry.language[2]), 0}; }
    if (entry.kind == "subtitle") { return {0x59, 8, static_cast<std::uint8_t>(entry.language[0]), static_cast<std::uint8_t>(entry.language[1]), static_cast<std::uint8_t>(entry.language[2]), 0x10, 0, 1, 0, 1}; }
    if (entry.kind == "teletext") { return {0x56, 5, static_cast<std::uint8_t>(entry.language[0]), static_cast<std::uint8_t>(entry.language[1]), static_cast<std::uint8_t>(entry.language[2]), 0x08, 0x00}; }
    return {};
}

inline std::uint8_t stream_type_of(const std::string& kind) { return kind == "video" ? 0x02 : kind == "audio" ? 0x04 : kind == "data" ? 0x0B : 0x06; }

inline std::uint8_t stream_type_of(const Source& source, const Source::Entry& entry)
{
    const auto given = source.stream_types.find(entry.pid);
    return given != source.stream_types.end() ? given->second : stream_type_of(entry.kind);
}

inline void packetise(std::vector<std::uint8_t>& out, std::uint16_t pid, const std::vector<std::uint8_t>& payload, std::uint8_t& counter)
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

inline std::vector<std::uint8_t> section_with_crc(std::vector<std::uint8_t> section)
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
inline std::vector<std::uint8_t> stream_of(const Source& source, Build build = {})
{
    std::vector<std::uint8_t> out;
    std::uint8_t pat_counter = build.first_counter;
    std::uint8_t map_counter = build.first_counter;
    packetise(out, 0, section_with_crc({0x00, 0, 0, 0, 1, 0xC1, 0, 0, 0, 1, static_cast<std::uint8_t>(0xE0 | (build.map >> 8)), static_cast<std::uint8_t>(build.map)}), pat_counter);
    std::vector<std::uint8_t> section{0x02, 0, 0, 0, 1, static_cast<std::uint8_t>(0xC0 | (build.version << 1) | (build.current_next ? 1 : 0)), 0, 0, static_cast<std::uint8_t>(0xE0 | (source.clock >> 8)),
        static_cast<std::uint8_t>(source.clock), 0xF0, 0};
    for (const auto& entry : source.components) {
        auto descriptors = descriptors_of(entry);
        if (const auto extra = source.extra_descriptors.find(entry.pid); extra != source.extra_descriptors.end()) {
            descriptors.insert(descriptors.end(), extra->second.begin(), extra->second.end());
        }
        section.insert(section.end(), {stream_type_of(source, entry), static_cast<std::uint8_t>(0xE0 | (entry.pid >> 8)), static_cast<std::uint8_t>(entry.pid),
            static_cast<std::uint8_t>(0xF0 | (descriptors.size() >> 8)), static_cast<std::uint8_t>(descriptors.size())});
        section.insert(section.end(), descriptors.begin(), descriptors.end());
    }
    packetise(out, build.map, section_with_crc(std::move(section)), map_counter);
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
            for (std::size_t i = 6; i < 12; ++i) { packet[i] = static_cast<std::uint8_t>(i); }
        } else {
            packet[3] = 0x10;
        }
        out.insert(out.end(), packet.begin(), packet.end());
    }
    return out;
}

inline std::uint16_t pid_of(const std::uint8_t* packet) { return static_cast<std::uint16_t>(((packet[1] & 0x1F) << 8) | packet[2]); }

inline std::multiset<std::uint16_t> pids_of(const std::vector<std::uint8_t>& stream)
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

inline ReadMap map_of(const std::vector<std::uint8_t>& stream)
{
    ReadMap read;
    std::vector<std::uint8_t> section;
    for (std::size_t at = 0; at + packet_size <= stream.size(); at += packet_size) {
        if (pid_of(&stream[at]) != map_pid) { continue; }
        if ((stream[at + 1] & 0x40) != 0) {
            if (read.found) { break; }
            read.found = true;
            section.assign(stream.begin() + static_cast<std::ptrdiff_t>(at + 5), stream.begin() + static_cast<std::ptrdiff_t>(at + packet_size));
        } else if (read.found) {
            section.insert(section.end(), stream.begin() + static_cast<std::ptrdiff_t>(at + 4), stream.begin() + static_cast<std::ptrdiff_t>(at + packet_size));
        }
        if (read.found && section.size() >= 3 && section.size() >= 3 + static_cast<std::size_t>(((section[1] & 0x0F) << 8) | section[2])) { break; }
    }
    if (!read.found || section.size() < 12) { return read; }
    const auto length = static_cast<std::size_t>(((section[1] & 0x0F) << 8) | section[2]);
    if (section.size() < 3 + length) { return read; }
    const std::vector<std::uint8_t> whole(section.begin(), section.begin() + static_cast<std::ptrdiff_t>(3 + length));
    read.version = static_cast<std::uint8_t>((whole[5] >> 1) & 0x1F);
    read.clock = static_cast<std::uint16_t>(((whole[8] & 0x1F) << 8) | whole[9]);
    read.crc_ok = crc_of(whole) == 0;
    const auto info = static_cast<std::size_t>(((whole[10] & 0x0F) << 8) | whole[11]);
    for (std::size_t entry = 12 + info; entry + 5 <= whole.size() - 4;) {
        read.pids.push_back(static_cast<std::uint16_t>(((whole[entry + 1] & 0x1F) << 8) | whole[entry + 2]));
        entry += 5U + static_cast<std::size_t>(((whole[entry + 3] & 0x0F) << 8) | whole[entry + 4]);
    }
    return read;
}

} // namespace qvn::testing::synthetic