#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <utility>

#include "domain/contract.hpp"

namespace qvn::application::teletext {

/// @brief Names the eight colours of a teletext page.
enum class TeletextColour : std::uint8_t {
    /// @brief Black.
    black,
    /// @brief Red.
    red,
    /// @brief Green.
    green,
    /// @brief Yellow.
    yellow,
    /// @brief Blue.
    blue,
    /// @brief Magenta.
    magenta,
    /// @brief Cyan.
    cyan,
    /// @brief White.
    white,
};

/// @brief Names how a cell takes part in a double height character.
enum class CellSize : std::uint8_t {
    /// @brief One cell high.
    normal,
    /// @brief The upper half of a double height character.
    double_height,
    /// @brief The lower half of the double height character in the cell above; the character and marks are those of that cell.
    double_height_lower,
};

/// @brief Describes one of the 25 by 40 cells of a page: what it shows and how.
struct TeletextCell {
    /// @brief The character, a space where nothing is shown; a mosaic is its sextant character.
    char32_t character = U' ';
    /// @brief The combining mark that goes with the character, or 0.
    char32_t combining = 0;
    /// @brief The colour of the character.
    TeletextColour foreground = TeletextColour::white;
    /// @brief The colour behind the character.
    TeletextColour background = TeletextColour::black;
    /// @brief Whether the cell is part of a double height character.
    CellSize size = CellSize::normal;
    /// @brief Whether the foreground flashes.
    bool flash = false;
    /// @brief Whether the cell is inside a box, the area a newsflash or subtitle page displays.
    bool boxed = false;
    /// @brief Whether the cell is displayed as a space until revealed.
    bool concealed = false;
    /// @brief Whether the character is a block mosaic.
    bool mosaic = false;
    /// @brief Whether a mosaic is drawn with a border around each block.
    bool separated = false;

    /// @brief Compares two cells.
    /// @param left The first cell.
    /// @param right The second cell.
    /// @return `true` if every field is equal.
    [[nodiscard]] friend bool operator==(const TeletextCell& left, const TeletextCell& right) noexcept = default;
};

/// @brief Holds the address of a page and the control bits of its header (ETSI EN 300 706, clause 9.3.1).
struct TeletextPageHeader {
    /// @brief The magazine, 1 to 8.
    std::uint8_t magazine;
    /// @brief The page number within the magazine, 0x00 to 0xFF; the digits are hexadecimal, 0xFF marks a filler header.
    std::uint8_t page;
    /// @brief The sub-code, four hexadecimal digits S4 S3 S2 S1, 0x0000 to 0x3F7F.
    std::uint16_t subcode;
    /// @brief C4: the packets of an earlier transmission of the page are to be erased.
    bool erase;
    /// @brief C5: the page is a newsflash.
    bool newsflash;
    /// @brief C6: the page is a subtitle.
    bool subtitle;
    /// @brief C7: the data of row 0 is not displayed.
    bool suppress_header;
    /// @brief C8: the page changed since its last transmission.
    bool update;
    /// @brief C9: the page is not in numerical order of a sequence.
    bool interrupted;
    /// @brief C10: the data of rows 1 to 24 is not displayed.
    bool inhibit_display;
    /// @brief C11: the service is in serial mode.
    bool serial;
    /// @brief C12, C13 and C14 read as the three bits of a national option designation, C12 first.
    std::uint8_t national_option;

    /// @brief Compares two headers.
    /// @param left The first header.
    /// @param right The second header.
    /// @return `true` if every field is equal.
    [[nodiscard]] friend bool operator==(const TeletextPageHeader& left, const TeletextPageHeader& right) noexcept = default;
};

/// @brief Holds a decoded page: its header and its grid of 25 rows by 40 columns.
class TeletextPage final {
public:
    /// @brief The rows of a page, row 0 the header.
    static constexpr std::size_t rows = 25;
    /// @brief The columns of a page.
    static constexpr std::size_t columns = 40;

    /// @brief Makes a page of spaces.
    /// @param header The header.
    explicit TeletextPage(const TeletextPageHeader& header) noexcept : header_(header) {}

    /// @brief Makes a page of spaces that carries the time stamp of its header.
    /// @param header The header.
    /// @param pts The presentation time stamp of the header packet, in 90 kHz ticks of 33 bits, or nothing.
    TeletextPage(const TeletextPageHeader& header, std::optional<std::uint64_t> pts) noexcept : header_(header), pts_(pts) {}

    /// @brief Gets the header.
    /// @return The header.
    [[nodiscard]] const TeletextPageHeader& header() const noexcept { return header_; }

    /// @brief Gets the presentation time stamp of the header packet.
    /// @return The time stamp in 90 kHz ticks of 33 bits, or nothing when the PES packet had none.
    [[nodiscard]] std::optional<std::uint64_t> pts() const noexcept { return pts_; }

    /// @brief Gets a cell.
    /// @param row The row, 0 to 24.
    /// @param column The column, 0 to 39.
    /// @return The cell.
    /// @details Precondition: the row and the column are inside the grid.
    [[nodiscard]] const TeletextCell& at(std::size_t row, std::size_t column) const
    {
        QVN_EXPECTS(row < rows && column < columns);
        return cells_[row * columns + column];
    }

    /// @brief Gets a cell for change.
    /// @param row The row, 0 to 24.
    /// @param column The column, 0 to 39.
    /// @return The cell.
    /// @details Precondition: the row and the column are inside the grid.
    [[nodiscard]] TeletextCell& at(std::size_t row, std::size_t column)
    {
        QVN_EXPECTS(row < rows && column < columns);
        return cells_[row * columns + column];
    }

    /// @brief Gets a row.
    /// @param index The row, 0 to 24.
    /// @return The 40 cells of the row.
    /// @details Precondition: the row is inside the grid.
    [[nodiscard]] std::span<const TeletextCell, columns> row(std::size_t index) const
    {
        QVN_EXPECTS(index < rows);
        return std::span<const TeletextCell, columns>(cells_.data() + index * columns, columns);
    }

    /// @brief Tells whether a row holds double height characters.
    /// @param index The row, 0 to 24.
    /// @return `true` if some cell of the row is the upper half of a double height character.
    /// @details Precondition: the row is inside the grid.
    [[nodiscard]] bool has_double_height(std::size_t index) const
    {
        const auto cells = row(index);
        return std::ranges::any_of(cells, [](const TeletextCell& cell) { return cell.size == CellSize::double_height; });
    }

    /// @brief Compares two pages.
    /// @param left The first page.
    /// @param right The second page.
    /// @return `true` if the headers, the time stamps and every cell are equal.
    [[nodiscard]] friend bool operator==(const TeletextPage& left, const TeletextPage& right) noexcept = default;

private:
    /// @brief The header.
    TeletextPageHeader header_;
    /// @brief The presentation time stamp of the header packet, if it had one.
    std::optional<std::uint64_t> pts_;
    /// @brief The cells, row by row.
    std::array<TeletextCell, rows * columns> cells_{};
};

} // namespace qvn::application::teletext
