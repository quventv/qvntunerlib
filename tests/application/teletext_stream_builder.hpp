#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "application/teletext/bit_reversal.hpp"
#include "application/teletext/hamming.hpp"
#include "application/teletext/teletext_packet.hpp"

namespace qvn::testing {

/// @brief Collects the packets a reader hands over.
class CollectingSink final : public application::teletext::TeletextPacketSink {
public:
    /// @brief Keeps a packet.
    /// @param found The packet.
    void packet(const application::teletext::TeletextPacket& found) override { packets.push_back(found); }

    /// @brief The packets handed over, in order.
    std::vector<application::teletext::TeletextPacket> packets;
};

/// @brief Writes teletext streams the way a broadcaster does, to feed the readers.
class TeletextStreamBuilder final {
public:
    /// @brief Makes a data block of 40 bytes that tells its own number.
    /// @param seed The first byte; each next byte is one more.
    /// @return The block.
    [[nodiscard]] std::array<std::uint8_t, 40> block(std::uint8_t seed) const
    {
        std::array<std::uint8_t, 40> data{};
        for (std::size_t at = 0; at < data.size(); ++at) { data[at] = static_cast<std::uint8_t>(seed + at); }
        return data;
    }

    /// @brief Writes one data unit of teletext.
    /// @param magazine The magazine, 1 to 8.
    /// @param row The packet address, 0 to 31.
    /// @param data The 40 bytes of the packet as they are to be read after decoding the transmission order.
    /// @param subtitle Whether the unit is a subtitle unit, id 0x03, instead of id 0x02.
    /// @return The 46 bytes of the unit, its id and length included.
    [[nodiscard]] std::vector<std::uint8_t> unit(unsigned magazine, unsigned row, const std::array<std::uint8_t, 40>& data, bool subtitle = false) const
    {
        const unsigned address = (row << 3) | (magazine & 7U);
        std::vector<std::uint8_t> bytes{static_cast<std::uint8_t>(subtitle ? 0x03 : 0x02), 44, 0xC0 | 0x07, 0xE4,
            bits_.reverse(nibbles_.encode(static_cast<std::uint8_t>(address & 0xFU))),
            bits_.reverse(nibbles_.encode(static_cast<std::uint8_t>(address >> 4)))};
        for (const std::uint8_t each : data) { bytes.push_back(bits_.reverse(each)); }
        return bytes;
    }

    /// @brief Writes the PES packet that carries units.
    /// @param units The data units, in order.
    /// @param stated_length Whether the PES packet states its length, as broadcasters do.
    /// @param header_filler The bytes the PES header holds beyond its fixed part and its time stamp.
    /// @param pts The presentation time stamp to put in the header, or nothing.
    /// @return The PES packet.
    [[nodiscard]] std::vector<std::uint8_t> pes(const std::vector<std::vector<std::uint8_t>>& units, bool stated_length = true,
        std::size_t header_filler = 0, std::optional<std::uint64_t> pts = std::nullopt) const
    {
        const std::size_t header_bytes = header_filler + (pts.has_value() ? 5 : 0);
        std::vector<std::uint8_t> body{0x80, static_cast<std::uint8_t>(pts.has_value() ? 0x80 : 0x00), static_cast<std::uint8_t>(header_bytes)};
        if (pts.has_value()) {
            const std::uint64_t value = *pts;
            body.push_back(static_cast<std::uint8_t>(0x21 | (((value >> 30) & 7U) << 1)));
            body.push_back(static_cast<std::uint8_t>((value >> 22) & 0xFFU));
            body.push_back(static_cast<std::uint8_t>((((value >> 15) & 0x7FU) << 1) | 1U));
            body.push_back(static_cast<std::uint8_t>((value >> 7) & 0xFFU));
            body.push_back(static_cast<std::uint8_t>(((value & 0x7FU) << 1) | 1U));
        }
        body.insert(body.end(), header_filler, 0x55);
        body.push_back(0x10);
        for (const auto& each : units) { body.insert(body.end(), each.begin(), each.end()); }
        const std::size_t length = stated_length ? body.size() : 0;
        std::vector<std::uint8_t> bytes{0x00, 0x00, 0x01, 0xBD, static_cast<std::uint8_t>(length >> 8), static_cast<std::uint8_t>(length & 0xFF)};
        bytes.insert(bytes.end(), body.begin(), body.end());
        return bytes;
    }

    /// @brief Cuts a PES packet into transport packets of one PID, the last padded with an adaptation field.
    /// @param pid The PID.
    /// @param pes_bytes The PES packet.
    /// @param first_counter The continuity counter of the first transport packet.
    /// @return The transport packets, 188 bytes each.
    [[nodiscard]] std::vector<std::array<std::uint8_t, 188>> transport(std::uint16_t pid, const std::vector<std::uint8_t>& pes_bytes,
        std::uint8_t first_counter = 0) const
    {
        std::vector<std::array<std::uint8_t, 188>> packets;
        std::size_t at = 0;
        std::uint8_t counter = first_counter;
        do {
            std::array<std::uint8_t, 188> packet{};
            packet.fill(0xFF);
            const std::size_t left = pes_bytes.size() - at;
            const std::size_t take = std::min<std::size_t>(left, 184);
            packet[0] = 0x47;
            packet[1] = static_cast<std::uint8_t>(((at == 0) ? 0x40 : 0x00) | ((pid >> 8) & 0x1F));
            packet[2] = static_cast<std::uint8_t>(pid & 0xFF);
            std::size_t payload_at = 4;
            if (take < 184) {
                packet[3] = static_cast<std::uint8_t>(0x30 | (counter & 0x0F));
                const std::size_t adaptation = 183 - take;
                packet[4] = static_cast<std::uint8_t>(adaptation);
                if (adaptation > 0) { packet[5] = 0x00; }
                payload_at = 5 + adaptation;
            } else {
                packet[3] = static_cast<std::uint8_t>(0x10 | (counter & 0x0F));
            }
            std::copy_n(pes_bytes.begin() + static_cast<std::ptrdiff_t>(at), take, packet.begin() + static_cast<std::ptrdiff_t>(payload_at));
            packets.push_back(packet);
            at += take;
            counter = static_cast<std::uint8_t>((counter + 1) & 0x0F);
        } while (at < pes_bytes.size());
        return packets;
    }

private:
    /// @brief Codes the nibbles of a packet address.
    application::teletext::Hamming84 nibbles_;
    /// @brief Reverses the bits of a byte, as the units carry them.
    application::teletext::BitReversal bits_;
};

} // namespace qvn::testing
