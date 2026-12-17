#pragma once

#include <cstddef>
#include <string>
#include <string_view>

#include "application/utf8_scalar.hpp"

namespace qvn::application {

/// @brief Writes text as the content of an XML 1.0 element, or as a double-quoted attribute value that holds no line break or tab.
class XmlText final {
public:
    /// @brief Escapes a text.
    /// @param text The text, in UTF-8 that may be invalid.
    /// @return The text with its markup characters escaped, each invalid byte replaced by U+FFFD and the characters
    /// XML 1.0 forbids removed.
    [[nodiscard]] std::string escaped(std::string_view text) const
    {
        std::string written;
        written.reserve(text.size());
        for (std::size_t at = 0; at < text.size();) {
            const Utf8Scalar scalar(text.substr(at));
            if (scalar.length == 0) {
                written += "\xEF\xBF\xBD";
                ++at;
                continue;
            }
            if (scalar.length == 1) {
                append_ascii(written, text[at]);
            } else if (scalar.value != 0xFFFE && scalar.value != 0xFFFF) {
                written.append(text.substr(at, scalar.length));
            }
            at += scalar.length;
        }
        return written;
    }

private:
    /// @brief Appends an ASCII character, escaped when it is markup; control characters except line feed and tab are dropped.
    /// @param written The text written so far.
    /// @param character The character.
    static void append_ascii(std::string& written, char character)
    {
        switch (character) {
        case '&': written += "&amp;"; return;
        case '<': written += "&lt;"; return;
        case '>': written += "&gt;"; return;
        case '"': written += "&quot;"; return;
        default: break;
        }
        if (static_cast<unsigned char>(character) >= 0x20 || character == '\n' || character == '\t') {
            written += character;
        }
    }
};

} // namespace qvn::application
