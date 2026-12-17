#pragma once

#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace qvn::testing {

/// @brief Builds known HDHomeRun frames using an independent bitwise checksum.
class HdHomeRunWireFixture final {
public:
    /// @brief The bytes of a frame.
    using Bytes = std::vector<std::uint8_t>;

    /// @brief The request every client broadcasts for any tuner, as captured on the wire.
    inline static const Bytes any_tuner{0x00, 0x02, 0x00, 0x0C, 0x01, 0x04, 0xFF, 0xFF, 0xFF, 0xFF,
        0x02, 0x04, 0xFF, 0xFF, 0xFF, 0xFF, 0x73, 0xCC, 0x7D, 0x8F};

    /// @brief Computes the checksum of a frame, bit by bit.
    /// @param bytes The bytes the checksum covers.
    /// @return The checksum.
    [[nodiscard]] std::uint32_t checksum(std::span<const std::uint8_t> bytes) const
    {
        std::uint32_t crc = 0xffffffffu;
        for (const auto byte : bytes) {
            crc ^= byte;
            for (unsigned bit = 0; bit < 8; ++bit) {
                crc = (crc >> 1) ^ ((crc & 1u) ? 0xedb88320u : 0u);
            }
        }
        return ~crc;
    }

    /// @brief Builds a frame.
    /// @param type The type of the frame.
    /// @param payload The payload.
    /// @return The frame, with its checksum.
    [[nodiscard]] Bytes frame(std::uint16_t type, std::span<const std::uint8_t> payload) const
    {
        Bytes bytes{static_cast<std::uint8_t>(type >> 8), static_cast<std::uint8_t>(type),
            static_cast<std::uint8_t>(payload.size() >> 8), static_cast<std::uint8_t>(payload.size())};
        bytes.insert(bytes.end(), payload.begin(), payload.end());
        const auto crc = checksum(bytes);
        for (unsigned shift = 0; shift < 32; shift += 8) {
            bytes.push_back(static_cast<std::uint8_t>(crc >> shift));
        }
        return bytes;
    }

    /// @brief Appends a text value to a payload.
    /// @param payload The payload.
    /// @param tag The tag of the value.
    /// @param value The text; its end byte is written.
    void text(Bytes& payload, std::uint8_t tag, std::string_view value) const
    {
        payload.push_back(tag);
        payload.push_back(static_cast<std::uint8_t>(value.size() + 1));
        payload.insert(payload.end(), value.begin(), value.end());
        payload.push_back(0);
    }
};

} // namespace qvn::testing
