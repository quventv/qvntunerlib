#pragma once

#include <array>
#include <cstdint>
#include <span>

namespace qvn::application {

/// @brief Computes the CRC-32 that MPEG-2 systems write at the end of a section: polynomial 0x04C11DB7, initial value 0xFFFFFFFF,
/// no reflection, no final exclusive or.
/// @details The checksum of a whole section, its own checksum included, is zero.
class Crc32Mpeg final {
public:
    /// @brief Computes the checksum of some bytes.
    /// @param bytes The bytes.
    /// @return The checksum.
    [[nodiscard]] constexpr std::uint32_t of(std::span<const std::uint8_t> bytes) const noexcept
    {
        std::uint32_t crc = 0xFFFFFFFFU;
        for (const auto byte : bytes) { crc = (crc << 8) ^ table[((crc >> 24) ^ byte) & 0xFFU]; }
        return crc;
    }

private:
    static constexpr std::array<std::uint32_t, 256> table = [] {
        std::array<std::uint32_t, 256> made{};
        for (std::uint32_t index = 0; index < 256; ++index) {
            std::uint32_t value = index << 24;
            for (int bit = 0; bit < 8; ++bit) { value = (value << 1) ^ ((value & 0x80000000U) != 0 ? 0x04C11DB7U : 0U); }
            made[index] = value;
        }
        return made;
    }();
};

} // namespace qvn::application