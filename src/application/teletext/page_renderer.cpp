#include "application/teletext/page_renderer.hpp"

namespace qvn::application::teletext {

namespace {

constexpr std::size_t header_text_column = 8;
constexpr std::uint8_t space_code = 0x20;
constexpr std::uint8_t at_sign_code = 0x2A;
constexpr std::size_t last_row = TeletextPage::rows - 1;

/// @brief The attributes in force at one position of a row.
struct Attributes {
    TeletextColour foreground = TeletextColour::white;
    TeletextColour background = TeletextColour::black;
    bool mosaic = false;
    bool separated = false;
    bool flash = false;
    bool boxed = false;
    bool concealed = false;
    bool hold = false;
    bool double_height = false;
};

/// The code of the spacing attribute Start Box, which opens a box only when sent twice in a row (clause 12.2, table 26).
constexpr std::uint8_t start_box = 0x0B;

/// @brief Reads the codes of one row in order and gives the cell of each, following the spacing attributes of clause 12.2.
/// @details An attribute is set-at, which takes effect on its own cell, or set-after, which takes effect from the next one.
class RowDecoder final {
public:
    RowDecoder(const CharacterSets& sets, NationalOption option, TeletextRenderStats& stats) noexcept
        : sets_(sets), option_(option), stats_(stats)
    {
    }

    /// @brief Takes the next code of the row.
    /// @param code The seven bit code.
    /// @return The cell it gives.
    [[nodiscard]] TeletextCell next(std::uint8_t code)
    {
        after_ = current_;
        TeletextCell cell;
        if (code < 0x20) {
            control(code);
            show_control(cell);
        } else {
            show_character(code, cell);
        }
        cell.foreground = current_.foreground;
        cell.background = current_.background;
        cell.flash = current_.flash;
        cell.boxed = current_.boxed;
        cell.concealed = current_.concealed;
        cell.size = current_.double_height ? CellSize::double_height : CellSize::normal;
        previous_ = code;
        if (after_.mosaic != current_.mosaic || after_.double_height != current_.double_height) { held_ = space_code; }
        current_ = after_;
        return cell;
    }

private:
    /// @brief Gives the character of a code that is not a control.
    void show_character(std::uint8_t code, TeletextCell& cell)
    {
        if (current_.mosaic && (code & 0x20U) != 0) {
            cell.character = sets_.mosaic(code);
            cell.mosaic = true;
            cell.separated = current_.separated;
            held_ = code;
            held_separated_ = current_.separated;
            return;
        }
        cell.character = sets_.national(option_, code);
    }

    /// @brief Gives what a control shows: a space, or the held mosaic when hold mosaics is in force in mosaics mode.
    void show_control(TeletextCell& cell) const
    {
        if (current_.hold && current_.mosaic && held_ != space_code) {
            cell.character = sets_.mosaic(held_);
            cell.mosaic = true;
            cell.separated = held_separated_;
        }
    }

    /// @brief Carries out a control: set-at on both states, set-after on the state of the next cell.
    void control(std::uint8_t code)
    {
        switch (code) {
        case 0x00: break;
        case 0x01: case 0x02: case 0x03: case 0x04: case 0x05: case 0x06: case 0x07:
            after_.mosaic = false;
            after_.foreground = static_cast<TeletextColour>(code);
            after_.concealed = false;
            break;
        case 0x08: after_.flash = true; break;
        case 0x09: current_.flash = false; after_.flash = false; break;
        case 0x0A: after_.boxed = false; break;
        case 0x0B: after_.boxed = after_.boxed || previous_ == start_box; break;
        case 0x0C:
            if (current_.double_height) { held_ = space_code; }
            current_.double_height = false;
            after_.double_height = false;
            break;
        case 0x0D: after_.double_height = true; break;
        case 0x0E: case 0x0F: case 0x10: break;
        case 0x11: case 0x12: case 0x13: case 0x14: case 0x15: case 0x16: case 0x17:
            after_.mosaic = true;
            after_.foreground = static_cast<TeletextColour>(code - 0x10);
            after_.concealed = false;
            break;
        case 0x18: current_.concealed = true; after_.concealed = true; break;
        case 0x19: current_.separated = false; after_.separated = false; break;
        case 0x1A: current_.separated = true; after_.separated = true; break;
        case 0x1B: ++stats_.ignored_escapes; break;
        case 0x1C: current_.background = TeletextColour::black; after_.background = TeletextColour::black; break;
        case 0x1D: current_.background = current_.foreground; after_.background = current_.foreground; break;
        case 0x1E: current_.hold = true; after_.hold = true; break;
        case 0x1F: after_.hold = false; break;
        default: break;
        }
    }

    const CharacterSets& sets_;
    NationalOption option_;
    TeletextRenderStats& stats_;
    Attributes current_;
    Attributes after_;
    std::uint8_t held_ = space_code;
    bool held_separated_ = false;
    std::uint8_t previous_ = space_code;
};

/// @brief Applies the triplets of packets X/26 to a page, following the active position they move.
class EnhancementWriter final {
public:
    EnhancementWriter(const CharacterSets& sets, bool g2_available, TeletextPage& page, TeletextRenderStats& stats) noexcept
        : sets_(sets), g2_available_(g2_available), page_(page), stats_(stats)
    {
    }

    /// @brief Carries out a triplet.
    /// @param triplet The 18 decoded bits: six of address, five of mode and seven of data.
    /// @return `false` when the triplet ends the enhancement data; otherwise, `true`.
    [[nodiscard]] bool apply(std::uint32_t triplet)
    {
        const unsigned address = triplet & 0x3FU;
        const unsigned mode = (triplet >> 6) & 0x1FU;
        const auto data = static_cast<std::uint8_t>((triplet >> 11) & 0x7FU);
        if (address >= first_row_address) { return command(address, mode); }
        place(address, mode, data);
        return true;
    }

private:
    /// @brief The first address that names a row group and not a column.
    static constexpr unsigned first_row_address = 40;

    /// @brief Carries out a row group triplet: a new active row, a return to the origin, or the end of the data.
    [[nodiscard]] bool command(unsigned address, unsigned mode)
    {
        if (mode == 0x1F && address == 63) { return false; }
        if (mode == 0x04) {
            row_ = address == first_row_address ? last_row : address - first_row_address;
        } else if (mode == 0x07 && address == 63) {
            row_ = 0;
            column_ = 0;
        } else {
            ++stats_.ignored_triplets;
        }
        return true;
    }

    /// @brief Puts the character a column group triplet names at the active position.
    void place(unsigned address, unsigned mode, std::uint8_t data)
    {
        column_ = address;
        char32_t character = 0;
        char32_t mark = 0;
        if (mode == 0x0F && g2_available_) {
            character = sets_.g2(data);
        } else if (mode >= 0x10) {
            const unsigned index = mode & 0x0FU;
            character = (index == 0 && data == at_sign_code) ? U'@' : sets_.basic(data);
            mark = sets_.combining(static_cast<std::uint8_t>(index));
        } else {
            ++stats_.ignored_triplets;
            return;
        }
        if (data >= 0x20 && row_ < TeletextPage::rows) {
            TeletextCell& cell = page_.at(row_, column_);
            cell.character = character;
            cell.combining = mark;
            cell.mosaic = false;
        }
    }

    const CharacterSets& sets_;
    bool g2_available_;
    TeletextPage& page_;
    TeletextRenderStats& stats_;
    std::size_t row_ = 0;
    std::size_t column_ = 0;
};
/// @brief Determines whether a row of the page holds double height characters.
bool has_double_height(const TeletextPage& page, std::size_t row)
{
    for (const auto& cell : page.row(row)) {
        if (cell.size == CellSize::double_height) { return true; }
    }
    return false;
}

} // namespace

TeletextPage TeletextPageRenderer::render(const TeletextPageContent& content, TeletextRenderStats& stats) const
{
    unsigned group = 0;
    unsigned option_bits = content.header.national_option;
    if (content.designation.has_value()) {
        group = (*content.designation >> 3) & 0x0FU;
        option_bits = *content.designation & 0x07U;
    }
    const SetDesignation designation = sets_.designate(group, option_bits);
    if (!designation.latin_g0.has_value()) { ++stats.unsupported_character_sets; }
    TeletextPage page(content.header, content.pts);
    render_text(content, designation.latin_g0.value_or(NationalOption::english), page, stats);
    enhance(content, page, stats, designation.latin_g2);
    return page;
}

void TeletextPageRenderer::render_text(const TeletextPageContent& content, NationalOption option, TeletextPage& page,
    TeletextRenderStats& stats) const
{
    bool under_double_height = false;
    for (std::size_t row = 0; row < TeletextPage::rows; ++row) {
        if (under_double_height) {
            render_below_double_height(row, page);
            if (content.rows[row].has_value()) { ++stats.rows_under_double_height; }
            under_double_height = false;
            continue;
        }
        if (content.rows[row].has_value()) {
            render_row(*content.rows[row], row == 0 ? header_text_column : 0, row, option, page, stats);
        }
        under_double_height = row < last_row && has_double_height(page, row);
    }
}

void TeletextPageRenderer::render_row(const TeletextRow& row, std::size_t first_column, std::size_t row_index, NationalOption option,
    TeletextPage& page, TeletextRenderStats& stats) const
{
    const OddParity parity;
    RowDecoder decoder(sets_, option, stats);
    for (std::size_t column = first_column; column < TeletextPage::columns; ++column) {
        const auto code = parity.decode(row[column]);
        if (!code.has_value()) { ++stats.parity_errors; }
        page.at(row_index, column) = decoder.next(code.value_or(space_code));
    }
}

void TeletextPageRenderer::render_below_double_height(std::size_t row_index, TeletextPage& page) const
{
    for (std::size_t column = 0; column < TeletextPage::columns; ++column) {
        const TeletextCell upper = page.at(row_index - 1, column);
        TeletextCell lower;
        if (upper.size == CellSize::double_height) {
            lower = upper;
            lower.size = CellSize::double_height_lower;
        } else {
            lower.background = upper.background;
        }
        page.at(row_index, column) = lower;
    }
}

void TeletextPageRenderer::enhance(const TeletextPageContent& content, TeletextPage& page, TeletextRenderStats& stats, bool g2_available) const
{
    EnhancementWriter writer(sets_, g2_available, page, stats);
    for (const auto& packet : content.enhancements) {
        if (!packet.has_value()) { return; }
        for (std::size_t at = 1; at + 3 <= packet->size(); at += 3) {
            const std::uint32_t word = (*packet)[at] | (std::uint32_t{(*packet)[at + 1]} << 8) | (std::uint32_t{(*packet)[at + 2]} << 16);
            const auto triplet = triplets_.decode(word);
            if (!triplet.has_value()) {
                ++stats.triplet_errors;
                continue;
            }
            if (!writer.apply(*triplet)) { return; }
        }
    }
}
} // namespace qvn::application::teletext
