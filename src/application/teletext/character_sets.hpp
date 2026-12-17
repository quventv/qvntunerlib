#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace qvn::application::teletext {

/// @brief Names a national option sub-set of the Latin G0 set (ETSI EN 300 706, table 36).
enum class NationalOption : std::uint8_t {
    /// @brief English.
    english,
    /// @brief German.
    german,
    /// @brief Swedish, Finnish and Hungarian.
    swedish_finnish_hungarian,
    /// @brief Italian.
    italian,
    /// @brief French.
    french,
    /// @brief Portuguese and Spanish.
    portuguese_spanish,
    /// @brief Czech and Slovak.
    czech_slovak,
    /// @brief Polish.
    polish,
    /// @brief Turkish.
    turkish,
    /// @brief Serbian, Croatian and Slovenian.
    serbian_croatian_slovenian,
    /// @brief Rumanian.
    rumanian,
    /// @brief Estonian.
    estonian,
    /// @brief Lettish and Lithuanian.
    lettish_lithuanian,
};

/// @brief Picks one entry of the table of default sets: a group and an option.
class SetSelection final {
public:
    /// @brief Makes a selection from its two parts.
    /// @param group The four bits 14 to 11 of the designation, 0 to 15.
    /// @param option The three bits 10 to 8, which a page header carries as C12, C13 and C14, C12 first.
    constexpr SetSelection(unsigned group, unsigned option) noexcept : group_(group), option_(option) {}

    /// @brief Reads a designation as a packet X/28 or M/29 gives it, the group in bits 6 to 3 and the option in bits 2 to 0.
    /// @param designation The seven bits.
    explicit constexpr SetSelection(std::uint8_t designation) noexcept : group_((designation >> 3) & 0x0FU), option_(designation & 0x07U) {}

    /// @brief Gets the group.
    /// @return The group.
    [[nodiscard]] constexpr unsigned group() const noexcept { return group_; }

    /// @brief Gets the option.
    /// @return The option.
    [[nodiscard]] constexpr unsigned option() const noexcept { return option_; }

private:
    /// @brief The group.
    unsigned group_;
    /// @brief The option.
    unsigned option_;
};

/// @brief Says which sets a designation of the standard selects, as far as this decoder has tables for them.
struct SetDesignation {
    /// @brief The national option sub-set of the Latin G0 set, or nothing for a G0 set this decoder has no table for.
    std::optional<NationalOption> latin_g0;
    /// @brief Whether the G2 set is the Latin one.
    bool latin_g2;
};

/// @brief Holds the code tables of teletext as constant data and maps a code to its Unicode character.
/// @details The Latin G0 and G2 sets, the 13 national option positions of the Latin G0 set, the diacritical marks of
/// column 4 of G2 and the block mosaics of G1 are those of ETSI EN 300 706 clause 15 (tables 35 to 37 and 47). The
/// mosaics become the sextant characters of Unicode, whose six cells are numbered as the teletext mosaic bits are.
/// A code with no character in a table gives a space.
class CharacterSets final {
public:
    /// @brief The number of positions of the Latin G0 set a national option sub-set replaces.
    static constexpr std::size_t national_positions = 13;

    /// @brief Gets a character of the Latin G0 set as a Level 1 page shows it.
    /// @param option The national option sub-set in use.
    /// @param code The seven bit code, 0x20 to 0x7F.
    /// @return The character; a space for a code below 0x20.
    [[nodiscard]] constexpr char32_t national(NationalOption option, std::uint8_t code) const noexcept
    {
        if (const auto at = position_of(code)) { return substitutions[static_cast<std::size_t>(option)][*at]; }
        return basic(code);
    }

    /// @brief Gets a character of the Latin G0 set as packets X/26 address it, with no national substitution.
    /// @param code The seven bit code, 0x20 to 0x7F.
    /// @return The character; a space for a code below 0x20.
    [[nodiscard]] constexpr char32_t basic(std::uint8_t code) const noexcept
    {
        if (code < 0x20) { return U' '; }
        if (code == 0x24) { return 0x00A4; }
        if (code == 0x7F) { return 0x25A0; }
        return static_cast<char32_t>(code & 0x7FU);
    }

    /// @brief Gets a character of the Latin G2 supplementary set, which holds the diacritical marks as spacing characters.
    /// @param code The seven bit code, 0x20 to 0x7F.
    /// @return The character; a space for a code below 0x20 or one the standard leaves empty.
    [[nodiscard]] constexpr char32_t g2(std::uint8_t code) const noexcept
    {
        return code < 0x20 || code > 0x7F ? U' ' : supplementary[code - 0x20U];
    }

    /// @brief Gets the combining character of a diacritical mark.
    /// @param mark The four bit index a packet X/26 gives: 1 to 15 are the marks of column 4 of G2 in order.
    /// @return The combining character, or 0 for no mark or for one the standard leaves empty.
    [[nodiscard]] constexpr char32_t combining(std::uint8_t mark) const noexcept
    {
        return mark < combining_marks.size() ? combining_marks[mark] : 0;
    }

    /// @brief Gets the block mosaic of a G1 code.
    /// @param code The seven bit code, in columns 2, 3, 6 and 7 of the table: bit 0 to 4 for the cells top left to bottom left
    /// in reading order and bit 6 for the bottom right.
    /// @return The sextant, half block or full block of Unicode, or a space for the empty mosaic.
    [[nodiscard]] constexpr char32_t mosaic(std::uint8_t code) const noexcept
    {
        const unsigned pattern = (code & 0x1FU) | ((code & 0x40U) >> 1);
        if (pattern == 0) { return U' '; }
        if (pattern == 63) { return 0x2588; }
        if (pattern == 21) { return 0x258C; }
        if (pattern == 42) { return 0x2590; }
        return static_cast<char32_t>(0x1FB00U + (pattern - 1U) - (pattern > 21 ? 1U : 0U) - (pattern > 42 ? 1U : 0U));
    }

    /// @brief Reads a designation of default sets (ETSI EN 300 706, table 32).
    /// @param selection The group and option.
    /// @return The sets; a reserved entry, a value out of range and a set without a table here give no Latin G0.
    [[nodiscard]] constexpr SetDesignation designate(const SetSelection& selection) const noexcept
    {
        const unsigned group = selection.group();
        const unsigned option = selection.option();
        if (group > 15 || option > 7) { return {std::nullopt, false}; }
        const std::int8_t entry = designations[group][option];
        // Table 34: Latin G2 pairs with Latin G0 sets.
        const bool latin_g2 = group <= 3 || (entry >= 0 && group != 8);
        if (entry < 0) { return {std::nullopt, latin_g2}; }
        return {static_cast<NationalOption>(entry), latin_g2};
    }

private:
    /// @brief The positions of the Latin G0 set the national option sub-sets replace, in table 36 order.
    static constexpr std::array<std::uint8_t, national_positions> positions{
        0x23, 0x24, 0x40, 0x5B, 0x5C, 0x5D, 0x5E, 0x5F, 0x60, 0x7B, 0x7C, 0x7D, 0x7E};

    /// @brief Finds the place of a code among the positions a national option sub-set replaces.
    /// @param code The seven bit code.
    /// @return The place, or nothing for a code no sub-set replaces.
    [[nodiscard]] static constexpr std::optional<std::size_t> position_of(std::uint8_t code) noexcept
    {
        for (std::size_t at = 0; at < positions.size(); ++at) {
            if (positions[at] == code) { return at; }
        }
        return std::nullopt;
    }

    /// @brief The characters of each national option sub-set at the 13 positions, in the order of `NationalOption`.
    static constexpr std::array<std::array<char32_t, national_positions>, 13> substitutions{{
        // english
        {0x00A3, 0x0024, 0x0040, 0x2190, 0x00BD, 0x2192, 0x2191, 0x0023, 0x2500, 0x00BC, 0x2016, 0x00BE, 0x00F7},
        // german
        {0x0023, 0x0024, 0x00A7, 0x00C4, 0x00D6, 0x00DC, 0x005E, 0x005F, 0x00B0, 0x00E4, 0x00F6, 0x00FC, 0x00DF},
        // swedish, finnish, hungarian
        {0x0023, 0x00A4, 0x00C9, 0x00C4, 0x00D6, 0x00C5, 0x00DC, 0x005F, 0x00E9, 0x00E4, 0x00F6, 0x00E5, 0x00FC},
        // italian
        {0x00A3, 0x0024, 0x00E9, 0x00B0, 0x00E7, 0x2192, 0x2191, 0x0023, 0x00F9, 0x00E0, 0x00F2, 0x00E8, 0x00EC},
        // french
        {0x00E9, 0x00EF, 0x00E0, 0x00EB, 0x00EA, 0x00F9, 0x00EE, 0x0023, 0x00E8, 0x00E2, 0x00F4, 0x00FB, 0x00E7},
        // portuguese, spanish
        {0x00E7, 0x0024, 0x00A1, 0x00E1, 0x00E9, 0x00ED, 0x00F3, 0x00FA, 0x00BF, 0x00FC, 0x00F1, 0x00E8, 0x00E0},
        // czech, slovak
        {0x0023, 0x016F, 0x010D, 0x0165, 0x017E, 0x00FD, 0x00ED, 0x0159, 0x00E9, 0x00E1, 0x011B, 0x00FA, 0x0161},
        // polish
        {0x0023, 0x0144, 0x0105, 0x017B, 0x015A, 0x0141, 0x0107, 0x00F3, 0x0119, 0x017C, 0x015B, 0x0142, 0x017A},
        // turkish
        {0x20BA, 0x011F, 0x0130, 0x015E, 0x00D6, 0x00C7, 0x00DC, 0x011E, 0x0131, 0x015F, 0x00F6, 0x00E7, 0x00FC},
        // serbian, croatian, slovenian
        {0x0023, 0x00CB, 0x010C, 0x0106, 0x017D, 0x0110, 0x0160, 0x00EB, 0x010D, 0x0107, 0x017E, 0x0111, 0x0161},
        // rumanian
        {0x0023, 0x00A4, 0x0162, 0x00C2, 0x015E, 0x0102, 0x00CE, 0x0131, 0x0163, 0x00E2, 0x015F, 0x0103, 0x00EE},
        // estonian
        {0x0023, 0x00F5, 0x0160, 0x00C4, 0x00D6, 0x017D, 0x00DC, 0x00D5, 0x0161, 0x00E4, 0x00F6, 0x017E, 0x00FC},
        // lettish, lithuanian
        {0x0023, 0x0024, 0x0160, 0x0117, 0x0119, 0x017D, 0x010D, 0x016B, 0x0161, 0x0105, 0x0173, 0x017E, 0x012F},
    }};

    /// @brief The Latin G2 supplementary set, codes 0x20 to 0x7F; column 4 holds the marks as spacing characters.
    static constexpr std::array<char32_t, 96> supplementary{
        // column 2
        0x0020, 0x00A1, 0x00A2, 0x00A3, 0x0024, 0x00A5, 0x0023, 0x00A7, 0x00A4, 0x2018, 0x201C, 0x00AB, 0x2190, 0x2191, 0x2192, 0x2193,
        // column 3
        0x00B0, 0x00B1, 0x00B2, 0x00B3, 0x00D7, 0x00B5, 0x00B6, 0x00B7, 0x00F7, 0x2019, 0x201D, 0x00BB, 0x00BC, 0x00BD, 0x00BE, 0x00BF,
        // column 4
        0x0020, 0x0060, 0x00B4, 0x02C6, 0x02DC, 0x00AF, 0x02D8, 0x02D9, 0x00A8, 0x0020, 0x02DA, 0x00B8, 0x005F, 0x02DD, 0x02DB, 0x02C7,
        // column 5
        0x2015, 0x00B9, 0x00AE, 0x00A9, 0x2122, 0x266A, 0x20AC, 0x2030, 0x03B1, 0x0020, 0x0020, 0x0020, 0x215B, 0x215C, 0x215D, 0x215E,
        // column 6
        0x2126, 0x00C6, 0x0110, 0x00AA, 0x0126, 0x0020, 0x0132, 0x013F, 0x0141, 0x00D8, 0x0152, 0x00BA, 0x00DE, 0x0166, 0x014A, 0x0149,
        // column 7
        0x0138, 0x00E6, 0x0111, 0x00F0, 0x0127, 0x0131, 0x0133, 0x0140, 0x0142, 0x00F8, 0x0153, 0x00DF, 0x00FE, 0x0167, 0x014B, 0x25A0,
    };

    /// @brief The combining characters of the marks of column 4 of the G2 set, by the four bit index of a packet X/26.
    static constexpr std::array<char32_t, 16> combining_marks{
        0, 0x0300, 0x0301, 0x0302, 0x0303, 0x0304, 0x0306, 0x0307, 0x0308, 0, 0x030A, 0x0327, 0x0332, 0x030B, 0x0328, 0x030C};

    /// @brief Table 32 for the sixteen groups of three-bit options: the `NationalOption` of the Latin G0 set, or -1.
    static constexpr std::array<std::array<std::int8_t, 8>, 16> designations{{
        {0, 1, 2, 3, 4, 5, 6, -1},
        {7, 1, 2, 3, 4, -1, 6, -1},
        {0, 1, 2, 3, 4, 5, 8, -1},
        {-1, -1, -1, -1, -1, 9, -1, 10},
        {-1, 1, 11, 12, -1, -1, 6, -1},
        {-1, -1, -1, -1, -1, -1, -1, -1},
        {-1, -1, -1, -1, -1, -1, 8, -1},
        {-1, -1, -1, -1, -1, -1, -1, -1},
        {0, -1, -1, -1, 4, -1, -1, -1},
        {-1, -1, -1, -1, -1, -1, -1, -1},
        {-1, -1, -1, -1, -1, -1, -1, -1},
        {-1, -1, -1, -1, -1, -1, -1, -1},
        {-1, -1, -1, -1, -1, -1, -1, -1},
        {-1, -1, -1, -1, -1, -1, -1, -1},
        {-1, -1, -1, -1, -1, -1, -1, -1},
        {-1, -1, -1, -1, -1, -1, -1, -1},
    }};
};

} // namespace qvn::application::teletext
