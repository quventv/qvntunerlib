#pragma once

#include <array>
#include <bit>
#include <cstdint>
#include <optional>

namespace qvn::application::teletext {

/// @brief Decodes the Hamming 8/4 code that protects the addresses and flags of a teletext packet.
/// @details A byte carries four data bits in the positions of a Hamming code with an overall odd parity bit: bit 0
/// holds P1, bits 1, 3, 5 and 7 hold D1 to D4, and bits 2, 4 and 6 hold P2, P3 and P4. A byte with one wrong bit is
/// corrected; one with two wrong bits is refused.
class Hamming84 final {
public:
    /// @brief Builds the decoding table.
    constexpr Hamming84() noexcept
    {
        decoding_.fill(invalid);
        for (std::uint8_t data = 0; data < 16; ++data) {
            const std::uint8_t word = encode(data);
            decoding_[word] = data;
            for (unsigned bit = 0; bit < 8; ++bit) { decoding_[word ^ (1U << bit)] = data; }
        }
    }

    /// @brief Gets the code word of four data bits.
    /// @param data The data, its high four bits ignored.
    /// @return The byte as it is transmitted.
    [[nodiscard]] constexpr std::uint8_t encode(std::uint8_t data) const noexcept
    {
        const unsigned d1 = data & 1U;
        const unsigned d2 = (data >> 1) & 1U;
        const unsigned d3 = (data >> 2) & 1U;
        const unsigned d4 = (data >> 3) & 1U;
        const unsigned p1 = 1U ^ d1 ^ d3 ^ d4;
        const unsigned p2 = 1U ^ d1 ^ d2 ^ d4;
        const unsigned p3 = 1U ^ d1 ^ d2 ^ d3;
        const unsigned p4 = 1U ^ p1 ^ d1 ^ p2 ^ d2 ^ p3 ^ d3 ^ d4;
        return static_cast<std::uint8_t>(p1 | (d1 << 1) | (p2 << 2) | (d2 << 3) | (p3 << 4) | (d3 << 5) | (p4 << 6) | (d4 << 7));
    }

    /// @brief Reads four data bits from a byte.
    /// @param word The byte as it was received.
    /// @return The data, or nothing when the byte has two or more wrong bits.
    [[nodiscard]] constexpr std::optional<std::uint8_t> decode(std::uint8_t word) const noexcept
    {
        const std::uint8_t data = decoding_[word];
        return data == invalid ? std::nullopt : std::optional<std::uint8_t>(data);
    }

private:
    /// @brief The mark of a byte that has two or more wrong bits.
    static constexpr std::uint8_t invalid = 0xFF;

    /// @brief The data of each byte, or `invalid`.
    std::array<std::uint8_t, 256> decoding_{};
};

/// @brief Decodes the Hamming 24/18 code that protects the triplets of an enhancement packet.
/// @details A triplet is 24 bits, sent least significant first in three bytes. Positions 1 to 24 count from bit 0;
/// positions 1, 2, 4, 8 and 16 hold parity of the groups of positions that have that bit set, position 24 holds the
/// parity of the whole word, and the 18 others hold data, D1 first. Every parity is odd. One wrong bit is corrected;
/// two are refused.
class Hamming2418 final {
public:
    /// @brief The most a decoded triplet holds: 18 data bits.
    static constexpr std::uint32_t data_mask = 0x3FFFF;

    /// @brief Gets the code word of 18 data bits.
    /// @param data The data, its high bits ignored.
    /// @return The 24 bits as they are transmitted, in the low bits of the result.
    [[nodiscard]] constexpr std::uint32_t encode(std::uint32_t data) const noexcept
    {
        data &= data_mask;
        std::uint32_t word = ((data & 0x1U) << 2) | ((data & 0xEU) << 3) | ((data & 0x7F0U) << 4) | ((data & 0x3F800U) << 5);
        for (unsigned group = 0; group < 5; ++group) {
            if (group_parity(word, group) == 0) { word |= 1U << ((1U << group) - 1U); }
        }
        if (std::popcount(word) % 2 == 0) { word |= 1U << 23; }
        return word;
    }

    /// @brief Reads 18 data bits from a triplet.
    /// @param word The 24 bits as they were received; the bits above them are ignored.
    /// @return The data, or nothing when the triplet has two or more wrong bits.
    [[nodiscard]] constexpr std::optional<std::uint32_t> decode(std::uint32_t word) const noexcept
    {
        word &= 0xFFFFFFU;
        unsigned locator = 0;
        for (unsigned bit = 0; bit < 23; ++bit) {
            if (((word >> bit) & 1U) != 0) { locator ^= bit + 1U; }
        }
        locator ^= 0x1FU;
        const bool whole_is_odd = std::popcount(word) % 2 != 0;
        if (locator != 0) {
            if (whole_is_odd || locator > 23) { return std::nullopt; }
            word ^= 1U << (locator - 1U);
        }
        return ((word & 0x000004U) >> 2) | ((word & 0x000070U) >> 3) | ((word & 0x007F00U) >> 4) | ((word & 0x7F0000U) >> 5);
    }

private:
    /// @brief Gets the parity of the positions of one parity group.
    /// @param word The word.
    /// @param group The index of the group, 0 to 4.
    /// @return 1 when the group holds an odd number of set bits, else 0.
    [[nodiscard]] constexpr unsigned group_parity(std::uint32_t word, unsigned group) const noexcept
    {
        unsigned parity = 0;
        for (unsigned bit = 0; bit < 23; ++bit) {
            if (((bit + 1U) & (1U << group)) != 0) { parity ^= (word >> bit) & 1U; }
        }
        return parity;
    }
};

/// @brief Reads the seven bit characters of a teletext row, each sent with an odd parity bit.
class OddParity final {
public:
    /// @brief Gets the byte that carries a character.
    /// @param character The character, its high bit ignored.
    /// @return The character with the parity bit set so the byte holds an odd number of set bits.
    [[nodiscard]] constexpr std::uint8_t encode(std::uint8_t character) const noexcept
    {
        const auto seven = static_cast<std::uint8_t>(character & 0x7FU);
        return std::popcount(seven) % 2 == 0 ? static_cast<std::uint8_t>(seven | 0x80U) : seven;
    }

    /// @brief Reads the character of a byte.
    /// @param word The byte as it was received.
    /// @return The seven bit character, or nothing when the parity is even.
    [[nodiscard]] constexpr std::optional<std::uint8_t> decode(std::uint8_t word) const noexcept
    {
        return std::popcount(word) % 2 == 0 ? std::nullopt : std::optional<std::uint8_t>(static_cast<std::uint8_t>(word & 0x7FU));
    }
};

} // namespace qvn::application::teletext
