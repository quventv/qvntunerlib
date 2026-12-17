#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <span>
#include <vector>

#include "adapters/tsduck/tsduck_service_filter.hpp"
#include "tsBinaryTable.h"
#include "tsDuckContext.h"
#include "tsOneShotPacketizer.h"
#include "tsPAT.h"
#include "tsPMT.h"
#include "tsSectionDemux.h"
#include "tsTSPacket.h"
#include "tsTableHandlerInterface.h"

// TSDuck's headers undefine CHECK: Catch comes after them.
#include <catch2/catch_test_macros.hpp>

using qvn::adapters::TsduckServiceFilter;
using qvn::domain::ServiceId;

namespace {

/// @brief Builds a multiplex of two services packet by packet.
class Multiplex final {
public:
    /// @brief Writes a programme association table.
    /// @param services The map packet identifier of each service.
    /// @param version The version of the table.
    void programmes(std::map<std::uint16_t, ts::PID> services, std::uint8_t version = 1)
    {
        ts::PAT table(version, true, 203, ts::PID_NULL);
        for (const auto& [service, map_pid] : services) {
            table.pmts[service] = map_pid;
        }
        append(table, ts::PID_PAT);
    }

    /// @brief Writes a programme map.
    /// @param service The service.
    /// @param map_pid The packet identifier of the map.
    /// @param clock The packet identifier of the clock.
    /// @param streams The packet identifiers of the streams.
    /// @param version The version of the table.
    void map(std::uint16_t service, ts::PID map_pid, ts::PID clock, std::vector<ts::PID> streams, std::uint8_t version = 1)
    {
        ts::PMT table(version, true, service, clock);
        for (const ts::PID pid : streams) {
            table.streams[pid].stream_type = 0x1B;
        }
        append(table, map_pid);
    }

    /// @brief Writes a programme map whose program and first stream each name a message PID.
    /// @param service The service.
    /// @param map_pid The packet identifier of the map.
    /// @param clock The packet identifier of the clock.
    /// @param stream The packet identifier of the stream.
    /// @param program_messages The message packet identifier the program names.
    /// @param stream_messages The message packet identifier the stream names.
    void protected_map(std::uint16_t service, ts::PID map_pid, ts::PID clock, ts::PID stream, ts::PID program_messages, ts::PID stream_messages)
    {
        ts::PMT table(1, true, service, clock);
        table.streams[stream].stream_type = 0x1B;
        const auto descriptor = [](ts::PID pid) {
            return std::array<std::uint8_t, 6>{0x09, 0x04, 0x06, 0x04, static_cast<std::uint8_t>(0xE0 | (pid >> 8)), static_cast<std::uint8_t>(pid & 0xFF)};
        };
        const auto program = descriptor(program_messages);
        const auto each_stream = descriptor(stream_messages);
        table.descs.add(program.data(), program.size());
        table.streams[stream].descs.add(each_stream.data(), each_stream.size());
        append(table, map_pid);
    }

    /// @brief Writes a programme map whose program carries descriptors given as bytes, and one stream.
    /// @param service The service.
    /// @param map_pid The packet identifier of the map.
    /// @param stream The packet identifier of the stream.
    /// @param descriptors The descriptors of the program.
    void described_map(std::uint16_t service, ts::PID map_pid, ts::PID stream, const std::vector<std::vector<std::uint8_t>>& descriptors)
    {
        ts::PMT table(1, true, service, stream);
        table.streams[stream].stream_type = 0x1B;
        for (const auto& each : descriptors) { table.descs.add(each.data(), each.size()); }
        append(table, map_pid);
    }

    /// @brief Writes a packet that carries a mark.
    /// @param pid The packet identifier.
    /// @param mark The byte that ends the packet.
    void payload(ts::PID pid, std::uint8_t mark)
    {
        ts::TSPacket packet = ts::NullPacket;
        packet.setPID(pid);
        packet.b[187] = mark;
        add(packet);
    }

    /// @brief The packets written so far.
    std::vector<std::uint8_t> bytes;

private:
    /// @brief Writes the packets of a table.
    /// @param table The table.
    /// @param pid The packet identifier.
    void append(const ts::AbstractTable& table, ts::PID pid)
    {
        ts::OneShotPacketizer packetizer(duck_, pid);
        packetizer.addTable(duck_, table);
        ts::TSPacketVector packets;
        packetizer.getPackets(packets);
        for (const ts::TSPacket& packet : packets) {
            add(packet);
        }
    }

    /// @brief Writes a packet; a packet identifier counts its packets across tables, like a multiplex.
    /// @param packet The packet.
    void add(ts::TSPacket packet)
    {
        packet.setCC(continuity_[packet.getPID()]++ & 0x0F);
        bytes.insert(bytes.end(), packet.b, packet.b + ts::PKT_SIZE);
    }

    /// @brief The context of the tables.
    ts::DuckContext duck_;
    /// @brief The continuity counter of each packet identifier.
    std::map<ts::PID, std::uint8_t> continuity_;
};

/// @brief Reads back the PIDs and programmes a filter kept.
class Kept final : private ts::TableHandlerInterface {
public:
    /// @brief Reads the packets.
    /// @param bytes What the filter kept.
    explicit Kept(const std::vector<std::uint8_t>& bytes) : demux_(duck_, this)
    {
        demux_.addPID(ts::PID_PAT);
        for (std::size_t at = 0; at + ts::PKT_SIZE <= bytes.size(); at += ts::PKT_SIZE) {
            ts::TSPacket packet;
            std::copy_n(bytes.begin() + static_cast<std::ptrdiff_t>(at), ts::PKT_SIZE, packet.b);
            pids.insert(packet.getPID());
            marks.push_back(packet.b[187]);
            demux_.feedPacket(packet);
        }
    }

    /// @brief The packet identifiers kept.
    std::set<ts::PID> pids;
    /// @brief The marks of the packets kept.
    std::vector<std::uint8_t> marks;
    /// @brief The map packet identifier of each service the last table names.
    std::map<std::uint16_t, ts::PID> programmes;

private:
    /// @inheritdoc
    void handleTable(ts::SectionDemux&, const ts::BinaryTable& table) override
    {
        const ts::PAT read(duck_, table);
        programmes.clear();
        for (const auto& [service, map_pid] : read.pmts) {
            programmes[service] = map_pid;
        }
    }

    /// @brief The context of the tables.
    ts::DuckContext duck_;
    /// @brief Reads the association table.
    ts::SectionDemux demux_;
};

/// @brief Writes the association table and the maps of two services.
/// @param multiplex The multiplex.
void two_services(Multiplex& multiplex)
{
    multiplex.programmes({{1551, 0x100}, {1552, 0x200}});
    multiplex.map(1551, 0x100, 0x101, {0x101, 0x102});
    multiplex.map(1552, 0x200, 0x201, {0x201, 0x202});
}

} // namespace

TEST_CASE("One service passes with a programme table that names it alone", "[tsduck][filter]")
{
    Multiplex multiplex;
    two_services(multiplex);
    multiplex.payload(0x101, 1);
    multiplex.payload(0x201, 2);
    multiplex.payload(0x102, 3);
    multiplex.programmes({{1551, 0x100}, {1552, 0x200}});
    multiplex.payload(0x202, 4);
    TsduckServiceFilter filter{ServiceId(1551)};
    std::vector<std::uint8_t> kept;

    filter.filter(multiplex.bytes, kept);

    const Kept read(kept);
    CHECK(filter.found());
    CHECK(read.pids == std::set<ts::PID>{ts::PID_PAT, 0x100, 0x101, 0x102});
    CHECK(read.programmes == std::map<std::uint16_t, ts::PID>{{1551, 0x100}});
    CHECK(kept.size() % ts::PKT_SIZE == 0);
}

TEST_CASE("The map table of the service passes once the service is known", "[tsduck][filter]")
{
    Multiplex multiplex;
    two_services(multiplex);
    multiplex.map(1551, 0x100, 0x101, {0x101, 0x102});
    multiplex.map(1552, 0x200, 0x201, {0x201, 0x202});
    TsduckServiceFilter filter{ServiceId(1551)};
    std::vector<std::uint8_t> kept;

    filter.filter(multiplex.bytes, kept);

    const Kept read(kept);
    CHECK(read.pids.contains(0x100));
    CHECK_FALSE(read.pids.contains(0x200));
}

TEST_CASE("A map table that changes mid-stream moves what passes with it", "[tsduck][filter]")
{
    Multiplex multiplex;
    two_services(multiplex);
    multiplex.payload(0x102, 1);
    multiplex.payload(0x103, 2);
    multiplex.map(1551, 0x100, 0x101, {0x101, 0x103}, 2);
    multiplex.payload(0x102, 3);
    multiplex.payload(0x103, 4);
    TsduckServiceFilter filter{ServiceId(1551)};
    std::vector<std::uint8_t> kept;

    filter.filter(multiplex.bytes, kept);

    const Kept read(kept);
    CHECK(std::ranges::count(read.marks, 1) == 1);
    CHECK(std::ranges::count(read.marks, 2) == 0);
    CHECK(std::ranges::count(read.marks, 3) == 0);
    CHECK(std::ranges::count(read.marks, 4) == 1);
}

TEST_CASE("A programme table that moves the map table is followed, and one that drops the service ends it", "[tsduck][filter]")
{
    Multiplex multiplex;
    two_services(multiplex);
    multiplex.programmes({{1551, 0x300}, {1552, 0x200}}, 2);
    multiplex.map(1551, 0x300, 0x301, {0x301});
    multiplex.payload(0x101, 1);
    multiplex.payload(0x301, 2);
    multiplex.programmes({{1552, 0x200}}, 3);
    multiplex.payload(0x301, 3);
    TsduckServiceFilter filter{ServiceId(1551)};
    std::vector<std::uint8_t> kept;

    filter.filter(multiplex.bytes, kept);

    const Kept read(kept);
    CHECK(std::ranges::count(read.marks, 1) == 0);
    CHECK(std::ranges::count(read.marks, 2) == 1);
    CHECK(std::ranges::count(read.marks, 3) == 0);
    CHECK_FALSE(filter.found());
}

TEST_CASE("A service the multiplex never names keeps nothing", "[tsduck][filter]")
{
    Multiplex multiplex;
    two_services(multiplex);
    multiplex.payload(0x101, 1);
    TsduckServiceFilter filter{ServiceId(9999)};
    std::vector<std::uint8_t> kept;

    filter.filter(multiplex.bytes, kept);

    CHECK(kept.empty());
    CHECK_FALSE(filter.found());
}

TEST_CASE("Packets before the tables, without sync or cut short are dropped without harm", "[tsduck][filter]")
{
    Multiplex early;
    early.payload(0x101, 9);
    Multiplex multiplex;
    two_services(multiplex);
    multiplex.payload(0x101, 1);
    std::vector<std::uint8_t> bytes = early.bytes;
    bytes.insert(bytes.end(), multiplex.bytes.begin(), multiplex.bytes.end());
    std::vector<std::uint8_t> broken(ts::PKT_SIZE, 0x00);
    bytes.insert(bytes.end(), broken.begin(), broken.end());
    bytes.insert(bytes.end(), {0x47, 0x01, 0x01});
    TsduckServiceFilter filter{ServiceId(1551)};
    std::vector<std::uint8_t> kept;

    filter.filter(bytes, kept);
    filter.filter({}, kept);

    const Kept read(kept);
    CHECK(std::ranges::count(read.marks, 9) == 0);
    CHECK(std::ranges::count(read.marks, 1) == 1);
    CHECK(kept.size() % ts::PKT_SIZE == 0);
}

TEST_CASE("A multiplex fed one packet at a time gives the same stream as fed whole", "[tsduck][filter]")
{
    Multiplex multiplex;
    two_services(multiplex);
    for (std::uint8_t mark = 1; mark < 40; ++mark) {
        multiplex.payload(mark % 2 == 0 ? 0x101 : 0x201, mark);
        if (mark % 10 == 0) {
            multiplex.programmes({{1551, 0x100}, {1552, 0x200}});
        }
    }
    TsduckServiceFilter whole{ServiceId(1551)};
    TsduckServiceFilter piecewise{ServiceId(1551)};
    std::vector<std::uint8_t> kept_whole;
    std::vector<std::uint8_t> kept_piecewise;

    whole.filter(multiplex.bytes, kept_whole);
    for (std::size_t at = 0; at < multiplex.bytes.size(); at += ts::PKT_SIZE) {
        piecewise.filter(std::span(multiplex.bytes).subspan(at, ts::PKT_SIZE), kept_piecewise);
    }

    CHECK(kept_whole == kept_piecewise);
    CHECK_FALSE(kept_whole.empty());
}

TEST_CASE("The PIDs of entitlement control messages that the map names pass with the service", "[tsduck][filter]")
{
    Multiplex multiplex;
    multiplex.programmes({{1551, 0x100}, {1552, 0x200}});
    multiplex.protected_map(1551, 0x100, 0x101, 0x101, 0x150, 0x151);
    multiplex.protected_map(1552, 0x200, 0x201, 0x201, 0x250, 0x251);
    multiplex.payload(0x150, 1);
    multiplex.payload(0x151, 2);
    multiplex.payload(0x250, 3);
    multiplex.payload(0x251, 4);
    TsduckServiceFilter filter{ServiceId(1551)};
    std::vector<std::uint8_t> kept;

    filter.filter(multiplex.bytes, kept);

    const Kept read(kept);
    CHECK(std::ranges::count(read.marks, 1) == 1);
    CHECK(std::ranges::count(read.marks, 2) == 1);
    CHECK(std::ranges::count(read.marks, 3) == 0);
    CHECK(std::ranges::count(read.marks, 4) == 0);
}

TEST_CASE("A conditional access descriptor too short to name a PID keeps nothing", "[tsduck][filter]")
{
    Multiplex multiplex;
    multiplex.programmes({{1551, 0x100}});
    multiplex.described_map(1551, 0x100, 0x101, {{0x09, 0x03, 0x06, 0x04, 0xE1}});
    for (ts::PID pid = 0x101; pid < 0x200; ++pid) { multiplex.payload(pid, 1); }
    TsduckServiceFilter filter{ServiceId(1551)};
    std::vector<std::uint8_t> kept;

    filter.filter(multiplex.bytes, kept);

    CHECK(Kept(kept).pids == std::set<ts::PID>{ts::PID_PAT, 0x100, 0x101});
}

TEST_CASE("A conditional access descriptor that names the null PID keeps no null packet", "[tsduck][filter]")
{
    Multiplex multiplex;
    multiplex.programmes({{1551, 0x100}});
    multiplex.described_map(1551, 0x100, 0x101, {{0x09, 0x04, 0x06, 0x04, 0xFF, 0xFF}});
    multiplex.payload(0x101, 1);
    multiplex.payload(ts::PID_NULL, 2);
    TsduckServiceFilter filter{ServiceId(1551)};
    std::vector<std::uint8_t> kept;

    filter.filter(multiplex.bytes, kept);

    const Kept read(kept);
    CHECK(std::ranges::count(read.marks, 1) == 1);
    CHECK(std::ranges::count(read.marks, 2) == 0);
}