#pragma once

#include <cstdint>
#include <span>

namespace qvn::testing {

/// @brief Computes the checksum that ends a section of a transport stream.
/// @param bytes The section; with its checksum the result is zero.
/// @return The CRC-32 of MPEG-2.
[[nodiscard]] inline std::uint32_t section_crc(std::span<const std::uint8_t> bytes) noexcept
{
    std::uint32_t crc = 0xFFFFFFFFU;
    for (const auto byte : bytes) {
        crc ^= static_cast<std::uint32_t>(byte) << 24;
        for (int bit = 0; bit < 8; ++bit) { crc = (crc << 1) ^ ((crc & 0x80000000U) != 0 ? 0x04C11DB7U : 0U); }
    }
    return crc;
}

} // namespace qvn::testing
