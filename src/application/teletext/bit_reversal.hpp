#pragma once

#include <array>
#include <cstdint>

namespace qvn::application::teletext {

/// @brief Turns a byte around so its first transmitted bit becomes its least significant one.
class BitReversal final {
public:
    /// @brief Builds the table.
    constexpr BitReversal() noexcept
    {
        for (unsigned value = 0; value < 256; ++value) {
            unsigned turned = 0;
            for (unsigned bit = 0; bit < 8; ++bit) { turned |= ((value >> bit) & 1U) << (7U - bit); }
            table_[value] = static_cast<std::uint8_t>(turned);
        }
    }

    /// @brief Reverses the bits of a byte.
    /// @param value The byte.
    /// @return The byte with bit 0 and bit 7, bit 1 and bit 6, and so on exchanged.
    [[nodiscard]] constexpr std::uint8_t reverse(std::uint8_t value) const noexcept { return table_[value]; }

private:
    /// @brief The reversed byte of each byte.
    std::array<std::uint8_t, 256> table_{};
};

} // namespace qvn::application::teletext
