#pragma once

#include <string>

namespace qvn::application::teletext {

/// @brief Writes characters as UTF-8.
class Utf8Writer final {
public:
    /// @brief Appends a character.
    /// @param text The text to append to.
    /// @param character The character; a surrogate or a value past U+10FFFF is written as U+FFFD.
    void append(std::string& text, char32_t character) const
    {
        if ((character >= 0xD800 && character <= 0xDFFF) || character > 0x10FFFF) { character = 0xFFFD; }
        if (character < 0x80) {
            text.push_back(static_cast<char>(character));
        } else if (character < 0x800) {
            text.push_back(static_cast<char>(0xC0 | (character >> 6)));
            text.push_back(static_cast<char>(0x80 | (character & 0x3F)));
        } else if (character < 0x10000) {
            text.push_back(static_cast<char>(0xE0 | (character >> 12)));
            text.push_back(static_cast<char>(0x80 | ((character >> 6) & 0x3F)));
            text.push_back(static_cast<char>(0x80 | (character & 0x3F)));
        } else {
            text.push_back(static_cast<char>(0xF0 | (character >> 18)));
            text.push_back(static_cast<char>(0x80 | ((character >> 12) & 0x3F)));
            text.push_back(static_cast<char>(0x80 | ((character >> 6) & 0x3F)));
            text.push_back(static_cast<char>(0x80 | (character & 0x3F)));
        }
    }
};

} // namespace qvn::application::teletext