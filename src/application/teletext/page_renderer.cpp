#include "application/teletext/page_renderer.hpp"

#include <utility>

namespace qvn::application::teletext {

namespace {

/// @brief The column where the text of a header starts, after the page address the header packet holds.
constexpr std::size_t header_text_column = 8;
/// @brief The code of a space.
constexpr std::uint8_t space_code = 0x20;
/// @brief The code that a packet X/26 sends for the at sign.
constexpr std::uint8_t at_sign_code = 0x2A;
/// @brief The bit of a code that makes it a mosaic in the mosaic set.
constexpr std::uint8_t mosaic_bit = 0x20;
/// @brief The bytes of a triplet.
constexpr std::size_t triplet_bytes = 3;
/// @brief The index of the last row of a page.
constexpr std::size_t last_row = TeletextPage::rows - 1;

/// @brief The spacing attributes of EN 300 706 table 26, each with the code it is sent as.
enum class SpacingAttribute : std::uint8_t {
    alpha_black = 0x00,
    alpha_red,
    alpha_green,
    alpha_yellow,
    alpha_blue,
    alpha_magenta,
    alpha_cyan,
    alpha_white,
    flash,
    steady,
    end_box,
    start_box,
    normal_size,
    double_height,
    double_width,
    double_size,
    mosaic_black,
    mosaic_red,
    mosaic_green,
    mosaic_yellow,
    mosaic_blue,
    mosaic_magenta,
    mosaic_cyan,
    mosaic_white,
    conceal,
    contiguous_mosaic,
    separated_mosaic,
    escape,
    black_background,
    new_background,
    hold_mosaic,
    release_mosaic,
};
static_assert(static_cast<unsigned>(SpacingAttribute::release_mosaic) == 0x1F, "the spacing attributes must follow the codes of table 26");

/// @brief The code a character cell holds when it is a spacing attribute: every code below this is one.
constexpr std::uint8_t first_character_code = 0x20;

/// @brief The code of Start Box, which opens a box only when sent twice in a row.
constexpr std::uint8_t start_box_code = static_cast<std::uint8_t>(SpacingAttribute::start_box);

/// @brief The code that the colour attributes of the two families add their colour number to.
constexpr std::uint8_t mosaic_colour_base = static_cast<std::uint8_t>(SpacingAttribute::mosaic_black);

/// @brief Names the family of characters a colour attribute selects.
enum class CharacterFamily {
    /// @brief Letters, digits and punctuation.
    alphanumeric,
    /// @brief Block mosaics.
    mosaic,
};

/// @brief The attributes in force at one position of a row.
struct Attributes {
    /// @brief The colour of the characters.
    TeletextColour foreground = TeletextColour::white;
    /// @brief The colour behind them.
    TeletextColour background = TeletextColour::black;
    /// @brief Whether codes with the mosaic bit show block mosaics.
    bool mosaic = false;
    /// @brief Whether block mosaics are drawn apart.
    bool separated = false;
    /// @brief Whether the cells flash.
    bool flash = false;
    /// @brief Whether the cells belong to a box.
    bool boxed = false;
    /// @brief Whether the cells are concealed until revealed.
    bool concealed = false;
    /// @brief Whether a control shows the last mosaic.
    bool hold = false;
    /// @brief Whether the cells are double height.
    bool double_height = false;
};

/// @brief Reads the codes of one row in order and gives the cell of each, following the spacing attributes of clause 12.2.
/// @details An attribute is set-at, which takes effect on its own cell, or set-after, which takes effect from the next one.
class RowDecoder final {
public:
    /// @brief Makes the decoder of one row.
    /// @param sets The code tables.
    /// @param option The national option sub-set of the Latin G0 set.
    /// @param stats Counts what the decoder cannot use.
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
        if (code < first_character_code) {
            control(static_cast<SpacingAttribute>(code));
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
    /// @param code The code.
    /// @param cell Receives the character.
    void show_character(std::uint8_t code, TeletextCell& cell)
    {
        if (current_.mosaic && (code & mosaic_bit) != 0) {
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
    /// @param cell Receives the character.
    void show_control(TeletextCell& cell) const
    {
        if (current_.hold && current_.mosaic && held_ != space_code) {
            cell.character = sets_.mosaic(held_);
            cell.mosaic = true;
            cell.separated = held_separated_;
        }
    }

    /// @brief Carries out a spacing attribute: set-at on both states, set-after on the state of the next cell.
    /// @param attribute The attribute.
    void control(SpacingAttribute attribute)
    {
        switch (attribute) {
        case SpacingAttribute::alpha_black:
        case SpacingAttribute::alpha_red:
        case SpacingAttribute::alpha_green:
        case SpacingAttribute::alpha_yellow:
        case SpacingAttribute::alpha_blue:
        case SpacingAttribute::alpha_magenta:
        case SpacingAttribute::alpha_cyan:
        case SpacingAttribute::alpha_white: set_colour(static_cast<std::uint8_t>(attribute), CharacterFamily::alphanumeric); break;
        case SpacingAttribute::flash: after_.flash = true; break;
        case SpacingAttribute::steady: current_.flash = false; after_.flash = false; break;
        case SpacingAttribute::end_box: after_.boxed = false; break;
        case SpacingAttribute::start_box: after_.boxed = after_.boxed || previous_ == start_box_code; break;
        case SpacingAttribute::normal_size:
            if (current_.double_height) { held_ = space_code; }
            current_.double_height = false;
            after_.double_height = false;
            break;
        case SpacingAttribute::double_height: after_.double_height = true; break;
        case SpacingAttribute::double_width:
        case SpacingAttribute::double_size: break;
        case SpacingAttribute::mosaic_black:
        case SpacingAttribute::mosaic_red:
        case SpacingAttribute::mosaic_green:
        case SpacingAttribute::mosaic_yellow:
        case SpacingAttribute::mosaic_blue:
        case SpacingAttribute::mosaic_magenta:
        case SpacingAttribute::mosaic_cyan:
        case SpacingAttribute::mosaic_white: set_colour(static_cast<std::uint8_t>(static_cast<std::uint8_t>(attribute) - mosaic_colour_base), CharacterFamily::mosaic); break;
        case SpacingAttribute::conceal: current_.concealed = true; after_.concealed = true; break;
        case SpacingAttribute::contiguous_mosaic: current_.separated = false; after_.separated = false; break;
        case SpacingAttribute::separated_mosaic: current_.separated = true; after_.separated = true; break;
        case SpacingAttribute::escape: ++stats_.ignored_escapes; break;
        case SpacingAttribute::black_background: current_.background = TeletextColour::black; after_.background = TeletextColour::black; break;
        case SpacingAttribute::new_background: current_.background = current_.foreground; after_.background = current_.foreground; break;
        case SpacingAttribute::hold_mosaic: current_.hold = true; after_.hold = true; break;
        case SpacingAttribute::release_mosaic: after_.hold = false; break;
        }
    }

    /// @brief Sets the colour a colour attribute names, from the next cell on, and the family of characters it selects.
    /// @param colour The colour number.
    /// @param family The family of characters.
    void set_colour(std::uint8_t colour, CharacterFamily family)
    {
        after_.mosaic = family == CharacterFamily::mosaic;
        after_.foreground = static_cast<TeletextColour>(colour);
        after_.concealed = false;
    }

    /// @brief The code tables.
    const CharacterSets& sets_;
    /// @brief The national option sub-set.
    NationalOption option_;
    /// @brief Counts what the decoder cannot use.
    TeletextRenderStats& stats_;
    /// @brief The attributes in force at the cell being read.
    Attributes current_;
    /// @brief The attributes in force from the next cell.
    Attributes after_;
    /// @brief The last mosaic shown, which hold mosaics repeats.
    std::uint8_t held_ = space_code;
    /// @brief Whether the last mosaic was drawn apart.
    bool held_separated_ = false;
    /// @brief The code before the one being read.
    std::uint8_t previous_ = space_code;
};

/// @brief Says whether an X/26 triplet carries on or ends the enhancement data.
enum class EnhancementFlow {
    /// @brief More triplets follow.
    continues,
    /// @brief The data ends here.
    ends,
};

/// @brief The modes and addresses of a triplet of packet X/26 (EN 300 706 clause 12.3) that this decoder acts on.
struct Triplet {
    /// @brief The bits of the address.
    static constexpr unsigned address_width = 6;
    /// @brief The bits of the mode.
    static constexpr unsigned mode_width = 5;
    /// @brief The bits of the data.
    static constexpr unsigned data_width = 7;
    /// @brief The mask of the address.
    static constexpr unsigned address_mask = (1U << address_width) - 1U;
    /// @brief The mask of the mode.
    static constexpr unsigned mode_mask = (1U << mode_width) - 1U;
    /// @brief The mask of the data.
    static constexpr unsigned data_mask = (1U << data_width) - 1U;
    /// @brief The first address that names a row group and not a column.
    static constexpr unsigned first_row_address = 40;
    /// @brief The address that belongs to no row or column, used with the modes below.
    static constexpr unsigned no_address = 63;
    /// @brief The mode that sets the active row.
    static constexpr unsigned set_active_position = 0x04;
    /// @brief The mode that returns to the first cell of the page.
    static constexpr unsigned origin = 0x07;
    /// @brief The mode that ends the enhancement data.
    static constexpr unsigned termination = 0x1F;
    /// @brief The mode that puts a character of the G2 set.
    static constexpr unsigned g2_character = 0x0F;
    /// @brief The first of the modes that put a character of the G0 set with a mark; the low four bits name the mark.
    static constexpr unsigned first_g0_with_mark = 0x10;

    /// @brief The address: a column from 0 to 39, or a row group from 40 on.
    unsigned address;
    /// @brief The mode.
    unsigned mode;
    /// @brief The data.
    std::uint8_t data;
};

/// @brief Applies the triplets of packets X/26 to a page, following the active position they move.
class EnhancementWriter final {
public:
    /// @brief Makes the writer of the enhancements of a page.
    /// @param sets The code tables.
    /// @param designation The sets the page designates.
    /// @param page The page, which receives the characters.
    /// @param stats Counts what the writer cannot use.
    EnhancementWriter(const CharacterSets& sets, const SetDesignation& designation, TeletextPage& page, TeletextRenderStats& stats) noexcept
        : sets_(sets), designation_(designation), page_(page), stats_(stats)
    {
    }

    /// @brief Carries out a triplet.
    /// @param decoded The 18 decoded bits: six of address, five of mode and seven of data.
    /// @return Whether the enhancement data goes on or ends with this triplet.
    [[nodiscard]] EnhancementFlow apply(std::uint32_t decoded)
    {
        const Triplet triplet{decoded & Triplet::address_mask, (decoded >> Triplet::address_width) & Triplet::mode_mask,
            static_cast<std::uint8_t>((decoded >> (Triplet::address_width + Triplet::mode_width)) & Triplet::data_mask)};
        if (triplet.address >= Triplet::first_row_address) { return command(triplet); }
        place(triplet);
        return EnhancementFlow::continues;
    }

private:
    /// @brief Carries out a row group triplet: a new active row, a return to the origin, or the end of the data.
    /// @param triplet The triplet.
    /// @return Whether the data goes on.
    [[nodiscard]] EnhancementFlow command(const Triplet& triplet)
    {
        if (triplet.mode == Triplet::termination && triplet.address == Triplet::no_address) { return EnhancementFlow::ends; }
        if (triplet.mode == Triplet::set_active_position) {
            row_ = triplet.address == Triplet::first_row_address ? last_row : triplet.address - Triplet::first_row_address;
        } else if (triplet.mode == Triplet::origin && triplet.address == Triplet::no_address) {
            row_ = 0;
            column_ = 0;
        } else {
            ++stats_.ignored_triplets;
        }
        return EnhancementFlow::continues;
    }

    /// @brief Puts the character a column group triplet names at its column, which becomes the active position.
    /// @param triplet The triplet.
    void place(const Triplet& triplet)
    {
        char32_t character = 0;
        char32_t mark = 0;
        if (triplet.mode == Triplet::g2_character && designation_.latin_g2) {
            character = sets_.g2(triplet.data);
        } else if (triplet.mode >= Triplet::first_g0_with_mark) {
            const unsigned index = triplet.mode - Triplet::first_g0_with_mark;
            character = (index == 0 && triplet.data == at_sign_code) ? U'@' : sets_.basic(triplet.data);
            mark = sets_.combining(static_cast<std::uint8_t>(index));
        } else {
            ++stats_.ignored_triplets;
            return;
        }
        column_ = triplet.address;
        if (triplet.data >= first_character_code && row_ < TeletextPage::rows) {
            TeletextCell& cell = page_.at(row_, column_);
            cell.character = character;
            cell.combining = mark;
            cell.mosaic = false;
        }
    }

    /// @brief The code tables.
    const CharacterSets& sets_;
    /// @brief The sets the page designates.
    const SetDesignation& designation_;
    /// @brief The page that receives the characters.
    TeletextPage& page_;
    /// @brief Counts what the writer cannot use.
    TeletextRenderStats& stats_;
    /// @brief The row of the active position.
    std::size_t row_ = 0;
    /// @brief The column of the active position.
    std::size_t column_ = 0;
};

} // namespace

TeletextPage TeletextPageRenderer::render(const TeletextPageContent& content, TeletextRenderStats& stats) const
{
    const SetSelection selection = content.designation.transform([](std::uint8_t byte) { return SetSelection(byte); })
                                       .value_or(SetSelection(0, content.header.national_option));
    const SetDesignation designation = sets_.designate(selection);
    if (!designation.latin_g0.has_value()) { ++stats.unsupported_character_sets; }
    TeletextPage page(content.header, content.pts);
    render_text(content, designation.latin_g0.value_or(NationalOption::english), page, stats);
    enhance(content, page, stats, designation);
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
        if (const auto& shown = content.rows[row]; shown.has_value()) {
            render_row(*shown, RowTarget{page, row, row == 0 ? header_text_column : 0}, option, stats);
        }
        under_double_height = row < last_row && page.has_double_height(row);
    }
}

void TeletextPageRenderer::render_row(const TeletextRow& row, const RowTarget& target, NationalOption option, TeletextRenderStats& stats) const
{
    const OddParity parity;
    RowDecoder decoder(sets_, option, stats);
    for (std::size_t column = target.first_column; column < TeletextPage::columns; ++column) {
        const auto code = parity.decode(row[column]);
        if (!code.has_value()) { ++stats.parity_errors; }
        target.page.at(target.row, column) = decoder.next(code.value_or(space_code));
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

void TeletextPageRenderer::enhance(const TeletextPageContent& content, TeletextPage& page, TeletextRenderStats& stats,
    const SetDesignation& designation) const
{
    EnhancementWriter writer(sets_, designation, page, stats);
    for (const auto& packet : content.enhancements) {
        if (!packet.has_value()) { return; }
        const TeletextRow& row = *packet;
        for (std::size_t at = 1; at + triplet_bytes <= row.size(); at += triplet_bytes) {
            const std::uint32_t word = row[at] | (std::uint32_t{row[at + 1]} << 8) | (std::uint32_t{row[at + 2]} << 16);
            const auto triplet = triplets_.decode(word);
            if (!triplet.has_value()) {
                ++stats.triplet_errors;
                continue;
            }
            if (writer.apply(*triplet) == EnhancementFlow::ends) { return; }
        }
    }
}

} // namespace qvn::application::teletext
