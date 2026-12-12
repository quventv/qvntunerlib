#pragma once

#include <algorithm>
#include <cstddef>
#include <string_view>

namespace qvn::application {

/// @brief Cuts UTF-8 text to a number of bytes without splitting a character.
/// @details The cut falls at the start of the character the limit falls in; text of continuation bytes alone leaves nothing.
/// The view borrows the text and is valid as long as the text is.
class Utf8Prefix final {
public:
    /// @brief Initializes the prefix.
    /// @param text The text.
    /// @param limit The most bytes the prefix may hold.
    constexpr Utf8Prefix(std::string_view text, std::size_t limit) noexcept : view_(text.substr(0, boundary(text, limit))) {}

    /// @brief Gets the prefix.
    /// @return The first characters of the text that fit in the limit.
    [[nodiscard]] constexpr std::string_view view() const noexcept { return view_; }

private:
    static constexpr unsigned char continuation_mask = 0xC0;
    static constexpr unsigned char continuation_marker = 0x80;

    static constexpr std::size_t boundary(std::string_view text, std::size_t limit) noexcept
    {
        std::size_t length = (std::min)(text.size(), limit);
        if (length == text.size()) { return length; }
        while (length != 0 && (static_cast<unsigned char>(text[length]) & continuation_mask) == continuation_marker) { --length; }
        return length;
    }

    std::string_view view_;
};

} // namespace qvn::application