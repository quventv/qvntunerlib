#include <catch2/catch_test_macros.hpp>
#include "../support/present.hpp"
#include <catch2/generators/catch_generators.hpp>
#include <array>
#include <set>
#include <string>

#include "application/teletext/character_sets.hpp"

using namespace qvn::application::teletext;

namespace {

const CharacterSets sets{};

} // namespace

TEST_CASE("A national option sub-set replaces the 13 positions and leaves every other code", "[teletext][charset]")
{
    struct Case {
        NationalOption option;
        std::uint8_t code;
        char32_t expected;
    };
    const auto each = GENERATE(Case{NationalOption::english, 0x23, 0x00A3}, Case{NationalOption::english, 0x7E, 0x00F7},
        Case{NationalOption::english, 0x5B, 0x2190}, Case{NationalOption::english, 0x7C, 0x2016}, Case{NationalOption::german, 0x5B, 0x00C4},
        Case{NationalOption::german, 0x7E, 0x00DF}, Case{NationalOption::italian, 0x7D, 0x00E8}, Case{NationalOption::italian, 0x23, 0x00A3},
        Case{NationalOption::french, 0x23, 0x00E9}, Case{NationalOption::french, 0x7E, 0x00E7}, Case{NationalOption::portuguese_spanish, 0x7B, 0x00FC},
        Case{NationalOption::portuguese_spanish, 0x7C, 0x00F1}, Case{NationalOption::czech_slovak, 0x24, 0x016F},
        Case{NationalOption::czech_slovak, 0x7E, 0x0161}, Case{NationalOption::polish, 0x24, 0x0144}, Case{NationalOption::polish, 0x5B, 0x017B},
        Case{NationalOption::turkish, 0x23, 0x20BA}, Case{NationalOption::turkish, 0x40, 0x0130}, Case{NationalOption::serbian_croatian_slovenian, 0x24, 0x00CB},
        Case{NationalOption::rumanian, 0x40, 0x0162}, Case{NationalOption::rumanian, 0x7C, 0x015F}, Case{NationalOption::estonian, 0x24, 0x00F5},
        Case{NationalOption::lettish_lithuanian, 0x7E, 0x012F}, Case{NationalOption::lettish_lithuanian, 0x5E, 0x010D}, Case{NationalOption::lettish_lithuanian, 0x5F, 0x016B}, Case{NationalOption::swedish_finnish_hungarian, 0x5D, 0x00C5},
        Case{NationalOption::swedish_finnish_hungarian, 0x24, 0x00A4});
    INFO(static_cast<int>(each.option) << " " << static_cast<int>(each.code));
    CHECK(sets.national(each.option, each.code) == each.expected);
}

TEST_CASE("Every national option sub-set leaves letters, digits and the space as they are", "[teletext][charset]")
{
    for (unsigned option = 0; option < 13; ++option) {
        for (const std::uint8_t code : std::array<std::uint8_t, 9>{0x20, 0x30, 0x39, 0x41, 0x5A, 0x61, 0x7A, 0x21, 0x2A}) {
            CHECK(sets.national(static_cast<NationalOption>(option), code) == static_cast<char32_t>(code));
        }
        CHECK(sets.national(static_cast<NationalOption>(option), 0x7F) == 0x25A0);
        CHECK(sets.national(static_cast<NationalOption>(option), 0x1F) == U' ');
    }
}

TEST_CASE("Every national option sub-set puts a different character at each of its 13 positions than the plain set does where it differs", "[teletext][charset]")
{
    constexpr std::array<std::uint8_t, 13> positions{0x23, 0x24, 0x40, 0x5B, 0x5C, 0x5D, 0x5E, 0x5F, 0x60, 0x7B, 0x7C, 0x7D, 0x7E};
    std::set<std::u32string> rows;
    for (unsigned option = 0; option < 13; ++option) {
        std::u32string row;
        for (const std::uint8_t code : positions) { row.push_back(sets.national(static_cast<NationalOption>(option), code)); }
        CHECK(row.size() == positions.size());
        rows.insert(row);
    }
    CHECK(rows.size() == 13);
}

TEST_CASE("The Latin G0 set of the X/26 packets differs from ASCII at the currency sign and the block", "[teletext][charset]")
{
    CHECK(sets.basic(0x24) == 0x00A4);
    CHECK(sets.basic(0x7F) == 0x25A0);
    CHECK(sets.basic(0x23) == U'#');
    CHECK(sets.basic(0x40) == U'@');
    CHECK(sets.basic(0x7E) == U'~');
    CHECK(sets.basic(0x20) == U' ');
    CHECK(sets.basic(0x1F) == U' ');
    CHECK(sets.basic(0x00) == U' ');
}

TEST_CASE("The Latin G2 set gives its supplementary characters and a space where the standard has none", "[teletext][charset]")
{
    struct Case {
        std::uint8_t code;
        char32_t expected;
    };
    const auto each = GENERATE(Case{0x21, 0x00A1}, Case{0x23, 0x00A3}, Case{0x3D, 0x00BD}, Case{0x3F, 0x00BF}, Case{0x56, 0x20AC},
        Case{0x57, 0x2030}, Case{0x61, 0x00C6}, Case{0x6A, 0x0152}, Case{0x7A, 0x0153}, Case{0x7B, 0x00DF}, Case{0x7F, 0x25A0},
        Case{0x2C, 0x2190}, Case{0x2F, 0x2193}, Case{0x20, 0x0020}, Case{0x59, 0x0020}, Case{0x5A, 0x0020}, Case{0x5B, 0x0020},
        Case{0x65, 0x0020}, Case{0x1F, 0x0020}, Case{0x00, 0x0020}, Case{0x80, 0x0020}, Case{0xFF, 0x0020});
    INFO(static_cast<int>(each.code));
    CHECK(sets.g2(each.code) == each.expected);
}

TEST_CASE("The diacritical marks of column 4 are combining characters by their four bit index", "[teletext][charset]")
{
    constexpr std::array<char32_t, 16> expected{0, 0x0300, 0x0301, 0x0302, 0x0303, 0x0304, 0x0306, 0x0307, 0x0308, 0, 0x030A, 0x0327,
        0x0332, 0x030B, 0x0328, 0x030C};
    for (unsigned mark = 0; mark < 16; ++mark) {
        INFO(mark);
        CHECK(sets.combining(static_cast<std::uint8_t>(mark)) == expected[mark]);
    }
    CHECK(sets.combining(16) == 0);
    CHECK(sets.combining(255) == 0);
}

TEST_CASE("A block mosaic is the sextant of its bits", "[teletext][charset]")
{
    struct Case {
        std::uint8_t code;
        char32_t expected;
    };
    const auto each = GENERATE(Case{0x20, 0x0020}, Case{0x21, 0x1FB00}, Case{0x22, 0x1FB01}, Case{0x23, 0x1FB02}, Case{0x24, 0x1FB03},
        Case{0x3F, 0x1FB1D}, Case{0x7F, 0x2588}, Case{0x35, 0x258C}, Case{0x6A, 0x2590}, Case{0x60, 0x1FB1E}, Case{0x30, 0x1FB0F},
        Case{0x3E, 0x1FB1C}, Case{0x7E, 0x1FB3B});
    INFO(static_cast<int>(each.code));
    CHECK(sets.mosaic(each.code) == each.expected);
}

TEST_CASE("The 64 block mosaics are 64 different characters from the blocks and sextants of Unicode", "[teletext][charset]")
{
    std::set<char32_t> seen;
    for (unsigned code = 0x20; code < 0x80; ++code) {
        if (code >= 0x40 && code < 0x60) { continue; }
        const char32_t mosaic = sets.mosaic(static_cast<std::uint8_t>(code));
        seen.insert(mosaic);
        CHECK((mosaic == U' ' || mosaic == 0x2588 || mosaic == 0x258C || mosaic == 0x2590 || (mosaic >= 0x1FB00 && mosaic <= 0x1FB3B)));
    }
    CHECK(seen.size() == 64);
}

TEST_CASE("A designation of default sets selects the Latin sub-set of table 32", "[teletext][charset]")
{
    struct Case {
        unsigned group;
        unsigned option;
        bool latin;
        NationalOption expected;
    };
    const auto each = GENERATE(Case{0, 0, true, NationalOption::english}, Case{0, 1, true, NationalOption::german},
        Case{0, 2, true, NationalOption::swedish_finnish_hungarian}, Case{0, 3, true, NationalOption::italian},
        Case{0, 4, true, NationalOption::french}, Case{0, 5, true, NationalOption::portuguese_spanish},
        Case{0, 6, true, NationalOption::czech_slovak}, Case{1, 0, true, NationalOption::polish}, Case{1, 6, true, NationalOption::czech_slovak},
        Case{2, 6, true, NationalOption::turkish}, Case{2, 0, true, NationalOption::english}, Case{3, 5, true, NationalOption::serbian_croatian_slovenian},
        Case{3, 7, true, NationalOption::rumanian}, Case{4, 1, true, NationalOption::german}, Case{4, 2, true, NationalOption::estonian},
        Case{4, 3, true, NationalOption::lettish_lithuanian}, Case{4, 6, true, NationalOption::czech_slovak}, Case{6, 6, true, NationalOption::turkish},
        Case{8, 0, true, NationalOption::english}, Case{8, 4, true, NationalOption::french});
    INFO(each.group << " " << each.option);
    const auto designation = sets.designate(SetSelection{each.group, each.option});
    CHECK(qvn::testing::present(designation.latin_g0) == each.expected);
}

TEST_CASE("A reserved entry, a set without a table here and a value out of range give no Latin G0", "[teletext][charset]")
{
    struct Case {
        unsigned group;
        unsigned option;
    };
    const auto each = GENERATE(Case{0, 7}, Case{1, 5}, Case{1, 7}, Case{2, 7}, Case{3, 0}, Case{3, 6}, Case{4, 0}, Case{4, 4}, Case{4, 5},
        Case{4, 7}, Case{5, 0}, Case{5, 7}, Case{6, 0}, Case{6, 7}, Case{7, 3}, Case{8, 7}, Case{8, 1}, Case{9, 0}, Case{10, 5}, Case{10, 7},
        Case{11, 0}, Case{15, 7}, Case{16, 0}, Case{0, 8}, Case{255, 255});
    INFO(each.group << " " << each.option);
    CHECK_FALSE(sets.designate(SetSelection{each.group, each.option}).latin_g0.has_value());
}

TEST_CASE("The G2 set is Latin only where tables 32 and 34 pair it with a Latin G0 set", "[teletext][charset]")
{
    struct Case {
        unsigned group;
        unsigned option;
        bool latin;
    };
    const auto each = GENERATE(Case{0, 0, true}, Case{0, 7, true}, Case{3, 0, true}, Case{4, 0, false}, Case{4, 1, true}, Case{4, 4, false},
        Case{4, 5, false}, Case{4, 6, true}, Case{5, 0, false}, Case{6, 6, true}, Case{6, 7, false}, Case{7, 0, false}, Case{8, 0, false},
        Case{8, 4, false}, Case{9, 0, false}, Case{10, 5, false}, Case{11, 3, false});
    INFO(each.group << "/" << each.option);

    CHECK(sets.designate(SetSelection{each.group, each.option}).latin_g2 == each.latin);
}

TEST_CASE("A designation byte gives the group in its high bits and the option in its low bits", "[teletext][charset]")
{
    const auto byte = GENERATE(std::uint8_t{0x00}, std::uint8_t{0x0B}, std::uint8_t{0x23}, std::uint8_t{0x7F}, std::uint8_t{0x34});

    const SetSelection selection(byte);

    CHECK(selection.group() == static_cast<unsigned>((byte >> 3) & 0x0F));
    CHECK(selection.option() == static_cast<unsigned>(byte & 0x07));
}

TEST_CASE("A selection from a designation byte and one from its parts choose the same sets", "[teletext][charset]")
{
    const std::uint8_t italian_page = (3 << 3) | 6;

    CHECK(sets.designate(SetSelection(italian_page)).latin_g0 == sets.designate(SetSelection{3, 6}).latin_g0);
    CHECK(sets.designate(SetSelection(std::uint8_t{0x20})).latin_g0 == sets.designate(SetSelection{4, 0}).latin_g0);
}