#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>

#include "../support/precondition_trap.hpp"
#include "../support/present.hpp"
#include "application/teletext/pes_reader.hpp"
#include "teletext_stream_builder.hpp"

using namespace qvn;
using application::teletext::TeletextDataUnitReader;
using application::teletext::TeletextPesReader;
using application::teletext::TeletextReadStats;

namespace {

/// @brief The packet identifier the readers follow.
constexpr std::uint16_t pid = 0x1234;

/// @brief Feeds transport packets to a reader.
void feed_all(TeletextPesReader& reader, const std::vector<std::array<std::uint8_t, 188>>& packets)
{
    for (const auto& each : packets) { reader.feed(each); }
}

/// @brief Writes the PES packet of a teletext stream with an exact size, the units after the first one being stuffing.
/// @param build Writes the units.
/// @param size The size of the PES packet, prefix included; at least 58.
/// @param stated_length Whether the packet states its length.
/// @return The packet.
std::vector<std::uint8_t> pes_of_size(const testing::TeletextStreamBuilder& build, std::size_t size, bool stated_length)
{
    constexpr std::size_t fixed = 6 + 3 + 1;
    std::vector<std::vector<std::uint8_t>> units{build.unit(1, 1, build.block(1))};
    std::size_t left = size - fixed - units.front().size();
    while (left > 0) {
        std::size_t chunk = std::min<std::size_t>(left, 257);
        if (left - chunk == 1) { --chunk; }
        std::vector<std::uint8_t> stuffing(chunk, 0x00);
        stuffing[0] = 0xFF;
        stuffing[1] = static_cast<std::uint8_t>(chunk - 2);
        units.push_back(std::move(stuffing));
        left -= chunk;
    }
    return build.pes(units, stated_length);
}

} // namespace

TEST_CASE("A data unit of teletext gives its address and its block", "[teletext][reader]")
{
    const testing::TeletextStreamBuilder build;
    testing::CollectingSink sink;
    TeletextReadStats stats;
    const auto pes = build.pes({build.unit(3, 17, build.block(0x20))});

    TeletextDataUnitReader(sink, stats).read(std::span(pes).subspan(9 + 0));

    REQUIRE(sink.packets.size() == 1);
    CHECK(sink.packets[0].magazine == 3);
    CHECK(sink.packets[0].row == 17);
    CHECK_FALSE(sink.packets[0].subtitle);
    CHECK(sink.packets[0].data == build.block(0x20));
    CHECK(stats.data_units == 1);
    CHECK(stats.packets == 1);
}

TEST_CASE("Magazine 8 is sent as 0, a subtitle unit is marked and row 31 is read", "[teletext][reader]")
{
    const testing::TeletextStreamBuilder build;
    testing::CollectingSink sink;
    TeletextReadStats stats;
    const auto pes = build.pes({build.unit(8, 31, build.block(1), true), build.unit(1, 0, build.block(2))});

    TeletextDataUnitReader(sink, stats).read(std::span(pes).subspan(9));

    REQUIRE(sink.packets.size() == 2);
    CHECK(sink.packets[0].magazine == 8);
    CHECK(sink.packets[0].row == 31);
    CHECK(sink.packets[0].subtitle);
    CHECK(sink.packets[1].magazine == 1);
    CHECK(sink.packets[1].row == 0);
}

TEST_CASE("Units of other kinds are skipped by their length and the units around them are read", "[teletext][reader]")
{
    const testing::TeletextStreamBuilder build;
    testing::CollectingSink sink;
    TeletextReadStats stats;
    std::vector<std::uint8_t> data{0x10};
    for (const auto& each : {build.unit(1, 1, build.block(1)), std::vector<std::uint8_t>{0xFF, 3, 0xAA, 0xAA, 0xAA},
             std::vector<std::uint8_t>{0x05, 0}, build.unit(2, 2, build.block(2))}) {
        data.insert(data.end(), each.begin(), each.end());
    }

    TeletextDataUnitReader(sink, stats).read(data);

    CHECK(sink.packets.size() == 2);
    CHECK(stats.data_units == 2);
    CHECK(stats.malformed_data_units == 0);
}

TEST_CASE("A data identifier outside the EBU range is counted and nothing is read", "[teletext][reader]")
{
    const testing::TeletextStreamBuilder build;
    const auto identifier = GENERATE(0x00, 0x0F, 0x20, 0xFF);
    testing::CollectingSink sink;
    TeletextReadStats stats;
    auto data = build.unit(1, 1, build.block(1));
    data.insert(data.begin(), static_cast<std::uint8_t>(identifier));

    TeletextDataUnitReader(sink, stats).read(data);

    CHECK(sink.packets.empty());
    CHECK(stats.foreign_data_identifiers == 1);
}

TEST_CASE("Every data identifier from 0x10 to 0x1F is accepted", "[teletext][reader]")
{
    const testing::TeletextStreamBuilder build;
    const auto identifier = GENERATE(Catch::Generators::range(0x10, 0x20));
    testing::CollectingSink sink;
    TeletextReadStats stats;
    auto data = build.unit(1, 1, build.block(1));
    data.insert(data.begin(), static_cast<std::uint8_t>(identifier));

    TeletextDataUnitReader(sink, stats).read(data);

    CHECK(sink.packets.size() == 1);
}

TEST_CASE("A unit with a wrong length or a wrong framing code is counted and skipped", "[teletext][reader]")
{
    const testing::TeletextStreamBuilder build;
    testing::CollectingSink sink;
    TeletextReadStats stats;
    auto short_unit = build.unit(1, 1, build.block(1));
    short_unit[1] = 43;
    short_unit.pop_back();
    auto long_unit = build.unit(1, 1, build.block(1));
    long_unit[1] = 45;
    long_unit.push_back(0);
    auto framing = build.unit(1, 1, build.block(1));
    framing[3] = 0x27;
    std::vector<std::uint8_t> data{0x10};
    for (const auto& each : {short_unit, long_unit, framing, build.unit(4, 4, build.block(4))}) { data.insert(data.end(), each.begin(), each.end()); }

    TeletextDataUnitReader(sink, stats).read(data);

    REQUIRE(sink.packets.size() == 1);
    CHECK(sink.packets[0].magazine == 4);
    CHECK(stats.malformed_data_units == 3);
}

TEST_CASE("An address with one wrong bit is mended and one with two is counted", "[teletext][reader]")
{
    const testing::TeletextStreamBuilder build;
    testing::CollectingSink sink;
    TeletextReadStats stats;
    auto one_bit = build.unit(5, 9, build.block(1));
    one_bit[4] ^= 0x10;
    auto two_bits = build.unit(5, 9, build.block(1));
    two_bits[4] ^= 0x11;
    auto second_byte = build.unit(5, 9, build.block(1));
    second_byte[5] ^= 0x81;
    std::vector<std::uint8_t> data{0x10};
    for (const auto& each : {one_bit, two_bits, second_byte}) { data.insert(data.end(), each.begin(), each.end()); }

    TeletextDataUnitReader(sink, stats).read(data);

    REQUIRE(sink.packets.size() == 1);
    CHECK(sink.packets[0].magazine == 5);
    CHECK(sink.packets[0].row == 9);
    CHECK(stats.unreadable_addresses == 2);
}

TEST_CASE("A unit that claims more than is left ends the read without reading past the data", "[teletext][reader]")
{
    const testing::TeletextStreamBuilder build;
    const auto cut = GENERATE(1, 2, 3, 20, 45);
    testing::CollectingSink sink;
    TeletextReadStats stats;
    auto data = build.unit(1, 1, build.block(1));
    data.insert(data.begin(), 0x10);
    auto second = build.unit(2, 2, build.block(2));
    data.insert(data.end(), second.begin(), second.end());
    data.resize(data.size() - static_cast<std::size_t>(cut));

    TeletextDataUnitReader(sink, stats).read(data);

    CHECK(sink.packets.size() == 1);
    CHECK(stats.malformed_data_units == (cut >= 45 ? 0U : 1U));
}

TEST_CASE("Nothing, or a lone identifier, or a lone byte of a unit, reads no packet", "[teletext][reader]")
{
    testing::CollectingSink sink;
    TeletextReadStats stats;
    TeletextDataUnitReader reader(sink, stats);

    reader.read({});
    reader.read(std::vector<std::uint8_t>{0x10});
    reader.read(std::vector<std::uint8_t>{0x10, 0x02});

    CHECK(sink.packets.empty());
    CHECK(stats.malformed_data_units == 0);
}

TEST_CASE("A PES packet in one transport packet is read", "[teletext][reader]")
{
    const testing::TeletextStreamBuilder build;
    testing::CollectingSink sink;
    TeletextReadStats stats;
    TeletextPesReader reader(pid, sink, stats);

    feed_all(reader, build.transport(pid, build.pes({build.unit(1, 0, build.block(7))})));

    REQUIRE(sink.packets.size() == 1);
    CHECK(sink.packets[0].data == build.block(7));
    CHECK(stats.pes_packets == 1);
    CHECK(stats.transport_packets == 1);
}

TEST_CASE("A PES packet over several transport packets is read as soon as its stated length is reached", "[teletext][reader]")
{
    const testing::TeletextStreamBuilder build;
    testing::CollectingSink sink;
    TeletextReadStats stats;
    TeletextPesReader reader(pid, sink, stats);
    std::vector<std::vector<std::uint8_t>> units;
    units.reserve(10);
    for (unsigned row = 0; row < 10; ++row) { units.push_back(build.unit(2, row, build.block(static_cast<std::uint8_t>(row)))); }

    feed_all(reader, build.transport(pid, build.pes(units)));

    REQUIRE(sink.packets.size() == 10);
    for (unsigned row = 0; row < 10; ++row) { CHECK(sink.packets[row].row == row); }
    CHECK(stats.pes_packets == 1);
    CHECK(stats.transport_packets > 2);
}

TEST_CASE("A PES header with a time stamp or any filler is skipped", "[teletext][reader]")
{
    const testing::TeletextStreamBuilder build;
    const auto filler = GENERATE(0U, 5U, 10U, 255U);
    testing::CollectingSink sink;
    TeletextReadStats stats;
    TeletextPesReader reader(pid, sink, stats);

    feed_all(reader, build.transport(pid, build.pes({build.unit(1, 5, build.block(9))}, true, filler)));

    REQUIRE(sink.packets.size() == 1);
    CHECK(sink.packets[0].row == 5);
}

TEST_CASE("Two PES packets in a row are both read, in order", "[teletext][reader]")
{
    const testing::TeletextStreamBuilder build;
    testing::CollectingSink sink;
    TeletextReadStats stats;
    TeletextPesReader reader(pid, sink, stats);

    feed_all(reader, build.transport(pid, build.pes({build.unit(1, 1, build.block(1))}), 0));
    feed_all(reader, build.transport(pid, build.pes({build.unit(1, 2, build.block(2))}), 1));

    REQUIRE(sink.packets.size() == 2);
    CHECK(sink.packets[0].row == 1);
    CHECK(sink.packets[1].row == 2);
    CHECK(stats.continuity_gaps == 0);
}

TEST_CASE("A PES packet with no stated length ends when the next starts and at the flush", "[teletext][reader]")
{
    const testing::TeletextStreamBuilder build;
    testing::CollectingSink sink;
    TeletextReadStats stats;
    TeletextPesReader reader(pid, sink, stats);

    feed_all(reader, build.transport(pid, build.pes({build.unit(1, 1, build.block(1))}, false), 0));
    CHECK(sink.packets.empty());
    feed_all(reader, build.transport(pid, build.pes({build.unit(1, 2, build.block(2))}, false), 1));
    CHECK(sink.packets.size() == 1);
    reader.flush();

    REQUIRE(sink.packets.size() == 2);
    CHECK(sink.packets[1].row == 2);
}

TEST_CASE("The continuity counter wraps from 15 to 0", "[teletext][reader]")
{
    const testing::TeletextStreamBuilder build;
    testing::CollectingSink sink;
    TeletextReadStats stats;
    TeletextPesReader reader(pid, sink, stats);

    feed_all(reader, build.transport(pid, build.pes({build.unit(1, 1, build.block(1))}), 15));
    feed_all(reader, build.transport(pid, build.pes({build.unit(1, 2, build.block(2))}), 0));

    CHECK(sink.packets.size() == 2);
    CHECK(stats.continuity_gaps == 0);
}

TEST_CASE("A gap in the counter drops the PES packet in progress and the next start recovers", "[teletext][reader]")
{
    const testing::TeletextStreamBuilder build;
    testing::CollectingSink sink;
    TeletextReadStats stats;
    TeletextPesReader reader(pid, sink, stats);
    std::vector<std::vector<std::uint8_t>> units;
    units.reserve(10);
    for (unsigned row = 0; row < 10; ++row) { units.push_back(build.unit(2, row, build.block(static_cast<std::uint8_t>(row)))); }
    auto lost = build.transport(pid, build.pes(units), 0);
    REQUIRE(lost.size() > 2);
    lost.erase(lost.begin() + 1);

    feed_all(reader, lost);
    feed_all(reader, build.transport(pid, build.pes({build.unit(1, 20, build.block(3))}), 9));

    REQUIRE(sink.packets.size() == 1);
    CHECK(sink.packets[0].row == 20);
    CHECK(stats.continuity_gaps == 2);
}

TEST_CASE("A repeated transport packet is read once", "[teletext][reader]")
{
    const testing::TeletextStreamBuilder build;
    testing::CollectingSink sink;
    TeletextReadStats stats;
    TeletextPesReader reader(pid, sink, stats);
    std::vector<std::vector<std::uint8_t>> units;
    units.reserve(8);
    for (unsigned row = 0; row < 8; ++row) { units.push_back(build.unit(2, row, build.block(static_cast<std::uint8_t>(row)))); }
    const auto packets = build.transport(pid, build.pes(units), 3);
    REQUIRE(packets.size() > 1);

    reader.feed(packets[0]);
    reader.feed(packets[0]);
    for (std::size_t at = 1; at < packets.size(); ++at) { reader.feed(packets[at]); }

    CHECK(sink.packets.size() == 8);
    CHECK(stats.continuity_gaps == 0);
}

TEST_CASE("A transport packet marked in error drops the PES packet in progress", "[teletext][reader]")
{
    const testing::TeletextStreamBuilder build;
    testing::CollectingSink sink;
    TeletextReadStats stats;
    TeletextPesReader reader(pid, sink, stats);
    std::vector<std::vector<std::uint8_t>> units;
    units.reserve(10);
    for (unsigned row = 0; row < 10; ++row) { units.push_back(build.unit(2, row, build.block(static_cast<std::uint8_t>(row)))); }
    auto packets = build.transport(pid, build.pes(units), 0);
    packets[1][1] |= 0x80;

    feed_all(reader, packets);

    CHECK(sink.packets.empty());
    CHECK(stats.errored_transport_packets == 1);
}

TEST_CASE("A scrambled transport packet is counted and its payload is not read", "[teletext][reader]")
{
    const auto control = GENERATE(0x40U, 0x80U, 0xC0U);
    const testing::TeletextStreamBuilder build;
    testing::CollectingSink sink;
    TeletextReadStats stats;
    TeletextPesReader reader(pid, sink, stats);
    std::vector<std::vector<std::uint8_t>> units;
    units.reserve(10);
    for (unsigned row = 0; row < 10; ++row) { units.push_back(build.unit(2, row, build.block(static_cast<std::uint8_t>(row)))); }
    auto packets = build.transport(pid, build.pes(units), 0);
    packets[1][3] = static_cast<std::uint8_t>(packets[1][3] | control);

    feed_all(reader, packets);

    CHECK(sink.packets.empty());
    CHECK(stats.scrambled_transport_packets == 1);
    CHECK(stats.errored_transport_packets == 0);
}

TEST_CASE("A PES packet read after a scrambled one is read whole", "[teletext][reader]")
{
    const testing::TeletextStreamBuilder build;
    testing::CollectingSink sink;
    TeletextReadStats stats;
    TeletextPesReader reader(pid, sink, stats);
    auto scrambled = build.transport(pid, build.pes({build.unit(1, 1, build.block(1))}), 0);
    scrambled[0][3] = static_cast<std::uint8_t>(scrambled[0][3] | 0x80U);

    feed_all(reader, scrambled);
    feed_all(reader, build.transport(pid, build.pes({build.unit(1, 2, build.block(2))}), 5));

    REQUIRE(sink.packets.size() == 1);
    CHECK(sink.packets[0].row == 2);
    CHECK(stats.scrambled_transport_packets == 1);
}

TEST_CASE("A packet that is not a transport packet of the PID is counted and left", "[teletext][reader]")
{
    const testing::TeletextStreamBuilder build;
    testing::CollectingSink sink;
    TeletextReadStats stats;
    TeletextPesReader reader(pid, sink, stats);
    auto good = build.transport(pid, build.pes({build.unit(1, 1, build.block(1))}))[0];
    auto short_packet = std::vector<std::uint8_t>(good.begin(), good.end() - 1);
    auto bad_sync = good;
    bad_sync[0] = 0x46;
    auto other_pid = good;
    other_pid[2] ^= 0x01;
    auto reserved = good;
    reserved[3] = 0x00;
    auto long_adaptation = good;
    long_adaptation[3] = 0x30;
    long_adaptation[4] = 184;

    reader.feed(short_packet);
    reader.feed(bad_sync);
    reader.feed(other_pid);
    reader.feed(reserved);
    reader.feed(long_adaptation);
    reader.feed({});

    CHECK(sink.packets.empty());
    CHECK(stats.malformed_transport_packets == 5);
    CHECK(stats.foreign_transport_packets == 1);
    CHECK(stats.transport_packets == 6);
}

TEST_CASE("A transport packet with an adaptation field and no payload carries nothing", "[teletext][reader]")
{
    const testing::TeletextStreamBuilder build;
    testing::CollectingSink sink;
    TeletextReadStats stats;
    TeletextPesReader reader(pid, sink, stats);
    std::array<std::uint8_t, 188> only_adaptation{};
    only_adaptation.fill(0xFF);
    only_adaptation[0] = 0x47;
    only_adaptation[1] = static_cast<std::uint8_t>(pid >> 8);
    only_adaptation[2] = static_cast<std::uint8_t>(pid & 0xFF);
    only_adaptation[3] = 0x20;
    only_adaptation[4] = 183;

    reader.feed(only_adaptation);
    feed_all(reader, build.transport(pid, build.pes({build.unit(1, 1, build.block(1))}), 0));

    CHECK(sink.packets.size() == 1);
    CHECK(stats.malformed_transport_packets == 0);
}

TEST_CASE("A PES packet with a bad header is rejected", "[teletext][reader]")
{
    const testing::TeletextStreamBuilder build;
    struct Case {
        std::size_t at;
        std::uint8_t value;
    };
    const auto bad = GENERATE(Case{0, 1}, Case{1, 1}, Case{2, 0}, Case{3, 0xE0}, Case{3, 0xBE}, Case{6, 0x00}, Case{6, 0x40}, Case{6, 0xC0}, Case{8, 200});
    testing::CollectingSink sink;
    TeletextReadStats stats;
    TeletextPesReader reader(pid, sink, stats);
    auto pes = build.pes({build.unit(1, 1, build.block(1))});
    pes[bad.at] = bad.value;

    feed_all(reader, build.transport(pid, pes));

    CHECK(sink.packets.empty());
    CHECK(stats.rejected_pes_packets == 1);
    CHECK(stats.pes_packets == 0);
}

TEST_CASE("A PES packet shorter than its header is rejected", "[teletext][reader]")
{
    const testing::TeletextStreamBuilder build;
    const auto size = GENERATE(1U, 5U, 8U);
    testing::CollectingSink sink;
    TeletextReadStats stats;
    TeletextPesReader reader(pid, sink, stats);
    auto pes = build.pes({build.unit(1, 1, build.block(1))}, false);
    pes.resize(size);

    feed_all(reader, build.transport(pid, pes));
    reader.flush();

    CHECK(sink.packets.empty());
    CHECK(stats.rejected_pes_packets == 1);
}

TEST_CASE("A PES packet that ends before its stated length gives the units it holds and is counted", "[teletext][reader]")
{
    const testing::TeletextStreamBuilder build;
    testing::CollectingSink sink;
    TeletextReadStats stats;
    TeletextPesReader reader(pid, sink, stats);
    auto pes = build.pes({build.unit(1, 1, build.block(1)), build.unit(1, 2, build.block(2))});
    pes.resize(pes.size() - 30);

    feed_all(reader, build.transport(pid, pes, 0));
    feed_all(reader, build.transport(pid, build.pes({build.unit(1, 3, build.block(3))}), 1));

    REQUIRE(sink.packets.size() == 2);
    CHECK(sink.packets[0].row == 1);
    CHECK(sink.packets[1].row == 3);
    CHECK(stats.truncated_pes_packets == 1);
    CHECK(stats.malformed_data_units == 1);
}

TEST_CASE("A PES packet with no stated length that grows past the limit is dropped and the next one is read", "[teletext][reader]")
{
    const testing::TeletextStreamBuilder build;
    testing::CollectingSink sink;
    TeletextReadStats stats;
    TeletextPesReader reader(pid, sink, stats);
    auto huge = build.pes({build.unit(1, 1, build.block(1))}, false);
    huge.resize(TeletextPesReader::max_pes_size + 1000, 0x00);

    feed_all(reader, build.transport(pid, huge, 0));
    feed_all(reader, build.transport(pid, build.pes({build.unit(1, 2, build.block(2))}), 12));

    REQUIRE(sink.packets.size() == 1);
    CHECK(sink.packets[0].row == 2);
    CHECK(stats.rejected_pes_packets == 1);
}

TEST_CASE("A PES packet that is not teletext is counted by its data identifier", "[teletext][reader]")
{
    const testing::TeletextStreamBuilder build;
    testing::CollectingSink sink;
    TeletextReadStats stats;
    TeletextPesReader reader(pid, sink, stats);
    auto pes = build.pes({build.unit(1, 1, build.block(1))});
    pes[9] = 0x00;

    feed_all(reader, build.transport(pid, pes));

    CHECK(sink.packets.empty());
    CHECK(stats.foreign_data_identifiers == 1);
    CHECK(stats.pes_packets == 1);
}

TEST_CASE("A reader refuses a PID of more than 13 bits", "[teletext][reader]")
{
    testing::CollectingSink sink;
    TeletextReadStats stats;

    CHECK_NOTHROW(TeletextPesReader(0x1FFF, sink, stats));
    const qvn::testing::PreconditionTrap trap;
    CHECK_THROWS_AS(TeletextPesReader(0x2000, sink, stats), qvn::testing::PreconditionViolation);
}

TEST_CASE("A flush with nothing in progress does nothing", "[teletext][reader]")
{
    testing::CollectingSink sink;
    TeletextReadStats stats;
    TeletextPesReader reader(pid, sink, stats);

    reader.flush();
    reader.flush();

    CHECK(sink.packets.empty());
    CHECK(stats.pes_packets == 0);
}

TEST_CASE("The time stamp of the PES header goes to each packet read from it", "[teletext][reader][pts]")
{
    const testing::TeletextStreamBuilder build;
    const auto pts = GENERATE(std::uint64_t{0}, std::uint64_t{1}, std::uint64_t{90'000}, std::uint64_t{123'456'789}, std::uint64_t{0x1FFFFFFFF},
        std::uint64_t{0x100000000});
    const auto filler = GENERATE(0U, 3U);
    testing::CollectingSink sink;
    TeletextReadStats stats;
    TeletextPesReader reader(pid, sink, stats);

    feed_all(reader, build.transport(pid, build.pes({build.unit(1, 1, build.block(1)), build.unit(1, 2, build.block(2))}, true, filler, pts)));

    REQUIRE(sink.packets.size() == 2);
    for (const auto& each : sink.packets) {
        CHECK(qvn::testing::present(each.pts) == pts);
    }
}

TEST_CASE("A PES packet with no time stamp gives packets with none", "[teletext][reader][pts]")
{
    const testing::TeletextStreamBuilder build;
    testing::CollectingSink sink;
    TeletextReadStats stats;
    TeletextPesReader reader(pid, sink, stats);

    feed_all(reader, build.transport(pid, build.pes({build.unit(1, 1, build.block(1))})));

    REQUIRE(sink.packets.size() == 1);
    CHECK_FALSE(sink.packets[0].pts.has_value());
}

TEST_CASE("A time stamp with a wrong marker or too short a header is left out and the packets are still read", "[teletext][reader][pts]")
{
    const testing::TeletextStreamBuilder build;
    struct Case {
        std::size_t at;
        std::uint8_t xor_with;
    };
    const auto bad = GENERATE(Case{9, 0x01}, Case{9, 0x20}, Case{9, 0x80}, Case{11, 0x01}, Case{13, 0x01});
    testing::CollectingSink sink;
    TeletextReadStats stats;
    TeletextPesReader reader(pid, sink, stats);
    auto pes = build.pes({build.unit(1, 1, build.block(1))}, true, 0, 90'000);
    pes[bad.at] ^= bad.xor_with;

    feed_all(reader, build.transport(pid, pes));

    REQUIRE(sink.packets.size() == 1);
    CHECK_FALSE(sink.packets[0].pts.has_value());
}

TEST_CASE("A PES header that flags a time stamp but is too short for one gives none", "[teletext][reader][pts]")
{
    const testing::TeletextStreamBuilder build;
    testing::CollectingSink sink;
    TeletextReadStats stats;
    TeletextPesReader reader(pid, sink, stats);
    auto pes = build.pes({build.unit(1, 1, build.block(1))});
    pes[7] = 0x80;

    feed_all(reader, build.transport(pid, pes));

    REQUIRE(sink.packets.size() == 1);
    CHECK_FALSE(sink.packets[0].pts.has_value());
}

TEST_CASE("A time stamp followed by a decoding time stamp is read", "[teletext][reader][pts]")
{
    const testing::TeletextStreamBuilder build;
    testing::CollectingSink sink;
    TeletextReadStats stats;
    TeletextPesReader reader(pid, sink, stats);
    auto pes = build.pes({build.unit(1, 1, build.block(1))}, true, 5, 4'000'000);
    pes[7] = 0xC0;
    pes[9] = static_cast<std::uint8_t>((pes[9] & 0x0F) | 0x30);

    feed_all(reader, build.transport(pid, pes));

    REQUIRE(sink.packets.size() == 1);
    CHECK(qvn::testing::present(sink.packets[0].pts) == 4'000'000);
}

TEST_CASE("A counter jump the adaptation field announces is not a gap and the PES packet goes on", "[teletext][reader]")
{
    const testing::TeletextStreamBuilder build;
    testing::CollectingSink sink;
    TeletextReadStats stats;
    TeletextPesReader reader(pid, sink, stats);
    std::vector<std::vector<std::uint8_t>> units;
    units.reserve(5);
    for (unsigned row = 0; row < 5; ++row) { units.push_back(build.unit(2, row, build.block(static_cast<std::uint8_t>(row)))); }
    auto packets = build.transport(pid, build.pes(units), 0);
    REQUIRE(packets.size() == 2);
    REQUIRE((packets[1][3] & 0x30) == 0x30);
    REQUIRE(packets[1][4] > 0);
    packets[1][3] = static_cast<std::uint8_t>((packets[1][3] & 0xF0) | 0x09);
    packets[1][5] |= 0x80;

    feed_all(reader, packets);

    CHECK(sink.packets.size() == 5);
    CHECK(stats.continuity_gaps == 0);
}

TEST_CASE("The same jump without the announcement is a gap and drops the PES packet", "[teletext][reader]")
{
    const testing::TeletextStreamBuilder build;
    testing::CollectingSink sink;
    TeletextReadStats stats;
    TeletextPesReader reader(pid, sink, stats);
    std::vector<std::vector<std::uint8_t>> units;
    units.reserve(5);
    for (unsigned row = 0; row < 5; ++row) { units.push_back(build.unit(2, row, build.block(static_cast<std::uint8_t>(row)))); }
    auto packets = build.transport(pid, build.pes(units), 0);
    REQUIRE(packets.size() == 2);
    packets[1][3] = static_cast<std::uint8_t>((packets[1][3] & 0xF0) | 0x09);

    feed_all(reader, packets);

    CHECK(sink.packets.empty());
    CHECK(stats.continuity_gaps == 1);
}

TEST_CASE("An adaptation field that leaves one byte of payload is read and one that leaves none is malformed", "[teletext][reader]")
{
    const testing::TeletextStreamBuilder build;
    testing::CollectingSink sink;
    TeletextReadStats stats;
    TeletextPesReader reader(pid, sink, stats);
    auto packet = build.transport(pid, build.pes({build.unit(1, 1, build.block(1))}))[0];
    packet[3] = 0x30;
    packet[4] = 182;
    auto full = packet;
    full[4] = 183;

    reader.feed(packet);
    CHECK(stats.malformed_transport_packets == 0);
    reader.feed(full);

    CHECK(stats.malformed_transport_packets == 1);
}

TEST_CASE("A damaged transport packet of a reserved control or with an adaptation field past its end drops the PES packet in progress", "[teletext][reader]")
{
    const testing::TeletextStreamBuilder build;
    testing::CollectingSink sink;
    TeletextReadStats stats;
    TeletextPesReader reader(pid, sink, stats);
    const auto packets = build.transport(pid, build.pes({build.unit(1, 1, build.block(1)), build.unit(1, 2, build.block(2))}, false), 0);
    REQUIRE(!packets.empty());
    auto damaged = packets[0];
    damaged[3] = 0x30;
    damaged[4] = 200;

    reader.feed(packets[0]);
    reader.feed(damaged);
    reader.flush();

    CHECK(stats.malformed_transport_packets == 1);
    CHECK(sink.packets.empty());
}

TEST_CASE("A PES packet of the largest size its length can state is read whole", "[teletext][reader]")
{
    const testing::TeletextStreamBuilder build;
    testing::CollectingSink sink;
    TeletextReadStats stats;
    TeletextPesReader reader(pid, sink, stats);
    const auto pes = pes_of_size(build, TeletextPesReader::max_pes_size, true);
    REQUIRE(pes.size() == TeletextPesReader::max_pes_size);
    REQUIRE(pes[4] == 0xFF);
    REQUIRE(pes[5] == 0xFF);

    feed_all(reader, build.transport(pid, pes));

    REQUIRE(sink.packets.size() == 1);
    CHECK(sink.packets[0].data == build.block(1));
    CHECK(stats.pes_packets == 1);
    CHECK(stats.rejected_pes_packets == 0);
    CHECK(stats.truncated_pes_packets == 0);
    CHECK(stats.malformed_data_units == 0);
}

TEST_CASE("A PES packet with no stated length is read at the limit and dropped one byte past it", "[teletext][reader]")
{
    const testing::TeletextStreamBuilder build;
    testing::CollectingSink sink;
    TeletextReadStats stats;
    TeletextPesReader reader(pid, sink, stats);
    const auto at_limit = build.transport(pid, pes_of_size(build, TeletextPesReader::max_pes_size, false), 0);
    const auto past_limit = build.transport(pid, pes_of_size(build, TeletextPesReader::max_pes_size + 1, false),
        static_cast<std::uint8_t>(at_limit.size() & 0x0F));

    feed_all(reader, at_limit);
    reader.flush();
    CHECK(sink.packets.size() == 1);
    CHECK(stats.pes_packets == 1);
    CHECK(stats.rejected_pes_packets == 0);

    feed_all(reader, past_limit);
    reader.flush();

    CHECK(sink.packets.size() == 1);
    CHECK(stats.pes_packets == 1);
    CHECK(stats.rejected_pes_packets == 1);
}
