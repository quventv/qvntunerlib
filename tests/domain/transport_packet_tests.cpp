#include <array>
#include <cstdint>
#include <utility>

#include <catch2/catch_test_macros.hpp>

#include "domain/transport_packet.hpp"

using namespace qvn::domain;

namespace {

/// @brief A transport packet.
using Packet = std::array<std::uint8_t, transport_packet_size>;

/// @brief Makes a packet with the sync byte and the first bytes of a header.
/// @param second The second byte.
/// @param third The third byte.
/// @param fourth The fourth byte.
/// @return The packet; the rest is zero.
Packet packet_of(std::uint8_t second, std::uint8_t third, std::uint8_t fourth)
{
    Packet packet{};
    packet[0] = transport_sync_byte;
    packet[1] = second;
    packet[2] = third;
    packet[3] = fourth;
    return packet;
}

} // namespace

TEST_CASE("A packet without the sync byte has no header", "[domain][transport]")
{
    Packet packet = packet_of(0, 0, 0x10);
    packet[0] = 0x46;

    CHECK_FALSE(TransportPacketHeader::parse(packet).has_value());
}

TEST_CASE("The flags and the identifier of the header are read from their bits", "[domain][transport]")
{
    const auto packet = packet_of(0xE1, 0x23, 0x10);

    const auto header = TransportPacketHeader::parse(packet);

    REQUIRE(header);
    CHECK(header->transport_error());
    CHECK(header->payload_unit_start());
    CHECK(header->transport_priority());
    CHECK(header->pid() == 0x0123);
}

TEST_CASE("Flags that are clear read as clear and the identifier takes thirteen bits", "[domain][transport]")
{
    const auto packet = packet_of(0x1F, 0xFF, 0x10);

    const auto header = TransportPacketHeader::parse(packet);

    REQUIRE(header);
    CHECK_FALSE(header->transport_error());
    CHECK_FALSE(header->payload_unit_start());
    CHECK_FALSE(header->transport_priority());
    CHECK(header->pid() == null_packet_pid);
}

TEST_CASE("Every scrambling value of the header is read", "[domain][transport]")
{
    const std::array<std::pair<std::uint8_t, TransportScrambling>, 4> cases{{{0x10, TransportScrambling::clear},
        {0x50, TransportScrambling::reserved}, {0x90, TransportScrambling::even_key}, {0xD0, TransportScrambling::odd_key}}};
    for (const auto& [fourth, expected] : cases) {
        const auto packet = packet_of(0, 0, fourth);
        CHECK(TransportPacketHeader::parse(packet)->scrambling() == expected);
    }
}

TEST_CASE("The continuity counter takes the low four bits", "[domain][transport]")
{
    const auto packet = packet_of(0, 0, 0x1B);

    CHECK(TransportPacketHeader::parse(packet)->continuity_counter() == 0x0B);
}

TEST_CASE("A packet with a payload only has the payload after the header", "[domain][transport]")
{
    const auto packet = packet_of(0, 0, 0x10);
    const auto header = *TransportPacketHeader::parse(packet);

    CHECK(header.adaptation_control() == AdaptationControl::payload_only);
    CHECK(header.has_payload());
    CHECK_FALSE(header.has_adaptation_field());
    CHECK(header.payload_offset(packet) == 4);
}

TEST_CASE("An adaptation field moves the start of the payload past its length", "[domain][transport]")
{
    auto packet = packet_of(0, 0, 0x30);
    packet[4] = 7;
    const auto header = *TransportPacketHeader::parse(packet);

    CHECK(header.adaptation_control() == AdaptationControl::adaptation_and_payload);
    CHECK(header.has_adaptation_field());
    CHECK(header.payload_offset(packet) == 12);
}

TEST_CASE("An adaptation field of length zero still takes its length byte", "[domain][transport]")
{
    auto packet = packet_of(0, 0, 0x30);
    packet[4] = 0;

    CHECK(TransportPacketHeader::parse(packet)->payload_offset(packet) == 5);
}

TEST_CASE("The payload may be the last byte of the packet and no later", "[domain][transport]")
{
    auto packet = packet_of(0, 0, 0x30);
    packet[4] = 182;
    CHECK(TransportPacketHeader::parse(packet)->payload_offset(packet) == 187);

    packet[4] = 183;
    CHECK_FALSE(TransportPacketHeader::parse(packet)->payload_offset(packet).has_value());

    packet[4] = 255;
    CHECK_FALSE(TransportPacketHeader::parse(packet)->payload_offset(packet).has_value());
}

TEST_CASE("A packet with an adaptation field only has no payload", "[domain][transport]")
{
    auto packet = packet_of(0, 0, 0x20);
    packet[4] = 183;
    const auto header = *TransportPacketHeader::parse(packet);

    CHECK(header.adaptation_control() == AdaptationControl::adaptation_only);
    CHECK(header.has_adaptation_field());
    CHECK_FALSE(header.has_payload());
    CHECK_FALSE(header.payload_offset(packet).has_value());
}

TEST_CASE("A reserved adaptation control has neither a field nor a payload", "[domain][transport]")
{
    const auto packet = packet_of(0, 0, 0x00);
    const auto header = *TransportPacketHeader::parse(packet);

    CHECK(header.adaptation_control() == AdaptationControl::reserved);
    CHECK_FALSE(header.has_adaptation_field());
    CHECK_FALSE(header.has_payload());
    CHECK_FALSE(header.payload_offset(packet).has_value());
}

TEST_CASE("A discontinuity is announced only by the flag of an adaptation field that has a flags byte", "[domain][transport]")
{
    auto packet = packet_of(0, 0, 0x30);
    packet[4] = 7;
    packet[5] = 0x80;
    CHECK(TransportPacketHeader::parse(packet)->announces_discontinuity(packet));

    packet[5] = 0x7F;
    CHECK_FALSE(TransportPacketHeader::parse(packet)->announces_discontinuity(packet));

    packet[4] = 0;
    packet[5] = 0x80;
    CHECK_FALSE(TransportPacketHeader::parse(packet)->announces_discontinuity(packet));

    auto payload_only = packet_of(0, 0, 0x10);
    payload_only[4] = 7;
    payload_only[5] = 0x80;
    CHECK_FALSE(TransportPacketHeader::parse(payload_only)->announces_discontinuity(payload_only));

    auto field_only = packet_of(0, 0, 0x20);
    field_only[4] = 183;
    field_only[5] = 0x80;
    CHECK(TransportPacketHeader::parse(field_only)->announces_discontinuity(field_only));
}
