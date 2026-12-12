#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "application/teletext/teletext_page.hpp"
#include "teletext_page_builder.hpp"

namespace qvn::testing {

/// @brief The rows of a subtitle page: a row number and the text boxed in it from the fifth column.
using SubtitleRows = std::vector<std::pair<unsigned, std::string>>;

/// @brief Makes a subtitle page whose rows hold boxed text from column 5.
/// @param pts The presentation time stamp of the page, when it has one.
/// @param rows The rows and their texts.
/// @param magazine The magazine of the page.
/// @param number The page number.
/// @param erase Whether the header asks the display to be erased first.
/// @return The page.
[[nodiscard]] inline application::teletext::TeletextPage subtitle_page(std::optional<std::uint64_t> pts, const SubtitleRows& rows, std::uint8_t magazine = 8,
    std::uint8_t number = 0x88, bool erase = false)
{
    auto header = TeletextPageBuilder{}.plain_header(magazine, number);
    header.subtitle = true;
    header.erase = erase;
    application::teletext::TeletextPage page(header, pts);
    for (const auto& [row, text] : rows) {
        for (std::size_t at = 0; at < text.size(); ++at) {
            auto& cell = page.at(row, 5 + at);
            cell.character = static_cast<char32_t>(static_cast<unsigned char>(text[at]));
            cell.boxed = true;
        }
    }
    return page;
}

} // namespace qvn::testing