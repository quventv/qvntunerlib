#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace qvn::application {

/// @brief Decodes the first Unicode scalar of UTF-8 text.
struct Utf8Scalar final {
    /// @brief Initializes the scalar, leaving length zero on invalid input.
    /// @param text The remaining encoded bytes.
    explicit constexpr Utf8Scalar(std::string_view text) noexcept
    {
        if (text.empty()) {
            return;
        }
        const auto lead = static_cast<unsigned char>(text.front());
        const std::size_t size = lead < 0x80 ? 1 : (lead >> 5) == 0x6 ? 2 : (lead >> 4) == 0xE ? 3 : (lead >> 3) == 0x1E ? 4 : 0;
        if (size == 0 || size > text.size()) {
            return;
        }
        std::uint32_t scalar = size == 1 ? lead : lead & (0xFFu >> (size + 1));
        for (std::size_t next = 1; next < size; ++next) {
            const auto byte = static_cast<unsigned char>(text[next]);
            if ((byte >> 6) != 0x2) {
                return;
            }
            scalar = (scalar << 6) | (byte & 0x3Fu);
        }
        constexpr std::uint32_t least[] = {0, 0, 0x80, 0x800, 0x10000};
        if (scalar < least[size] || scalar > 0x10FFFF || (scalar >= 0xD800 && scalar <= 0xDFFF)) {
            return;
        }
        value = scalar;
        length = size;
    }

    /// @brief Gets the decoded scalar value.
    std::uint32_t value = 0;
    /// @brief Gets the sequence length, or zero when invalid.
    std::size_t length = 0;
};

} // namespace qvn::application
