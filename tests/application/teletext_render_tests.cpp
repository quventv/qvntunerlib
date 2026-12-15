#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>
#include <utility>
#include <vector>

#include "../support/precondition_trap.hpp"
#include "application/teletext/page_renderer.hpp"
#include "teletext_page_builder.hpp"

using namespace qvn;
using namespace qvn::application::teletext;

namespace {

const testing::TeletextPageBuilder build{};
const TeletextPageRenderer renderer{};

using Codes = std::vector<std::uint8_t>;

/// @brief Renders a page that has one row of text.
TeletextPage show_row(const Codes& codes, TeletextRenderStats& stats, unsigned row = 1, std::uint8_t option = 0)
{
    auto content = build.content(build.plain_header(1, 0, option));
    content.rows[row] = build.text(codes);
    return renderer.render(content, stats);
}

/// @brief Renders a page that has one row of text, ignoring the counts.
TeletextPage show_row(const Codes& codes, unsigned row = 1, std::uint8_t option = 0)
{
    TeletextRenderStats stats;
    return show_row(codes, stats, row, option);
}

constexpr std::uint8_t a = 'A';
constexpr std::uint8_t b = 'B';

} // namespace

TEST_CASE("Text is shown from the first column in white on black at normal size", "[teletext][render]")
{
    const auto page = show_row(Codes{'H', 'E', 'L', 'L', 'O'}, 3);

    CHECK(page.at(3, 0).character == U'H');
    CHECK(page.at(3, 4).character == U'O');
    CHECK(page.at(3, 5).character == U' ');
    CHECK(page.at(3, 39).character == U' ');
    for (std::size_t column = 0; column < TeletextPage::columns; ++column) {
        const auto& cell = page.at(3, column);
        CHECK(cell.foreground == TeletextColour::white);
        CHECK(cell.background == TeletextColour::black);
        CHECK(cell.size == CellSize::normal);
        CHECK_FALSE(cell.flash);
        CHECK_FALSE(cell.boxed);
        CHECK_FALSE(cell.concealed);
        CHECK_FALSE(cell.mosaic);
        CHECK(cell.combining == 0);
    }
}

TEST_CASE("A row that was not received is spaces and each received row is shown in its place", "[teletext][render]")
{
    auto content = build.content(build.plain_header());
    for (unsigned row = 1; row <= 24; ++row) { content.rows[row] = build.text(Codes{static_cast<std::uint8_t>('A' + row - 1)}); }
    content.rows[10].reset();
    TeletextRenderStats stats;

    const auto page = renderer.render(content, stats);

    for (unsigned row = 1; row <= 24; ++row) {
        CHECK(page.at(row, 0).character == (row == 10 ? U' ' : static_cast<char32_t>('A' + row - 1)));
        CHECK(page.at(row, 1) == TeletextCell{});
    }
    CHECK(page.row(10)[0] == TeletextCell{});
    CHECK(page.row(24)[0].character == U'X');
}

TEST_CASE("The header row shows its 32 characters from column 8 and nothing before", "[teletext][render]")
{
    auto content = build.content(build.plain_header());
    content.rows[0] = build.header_data(0x23, 0x0102, {}, "Hello");

    TeletextRenderStats stats;
    const auto page = renderer.render(content, stats);

    for (std::size_t column = 0; column < 8; ++column) { CHECK(page.at(0, column) == TeletextCell{}); }
    CHECK(page.at(0, 8).character == U'H');
    CHECK(page.at(0, 12).character == U'o');
    CHECK(page.at(0, 13).character == U' ');
    CHECK(stats.parity_errors == 0);
}

TEST_CASE("An alpha colour takes effect from the next position", "[teletext][render]")
{
    const auto page = show_row(Codes{0x01, a, 0x02, b});

    CHECK(page.at(1, 0).character == U' ');
    CHECK(page.at(1, 0).foreground == TeletextColour::white);
    CHECK(page.at(1, 1).foreground == TeletextColour::red);
    CHECK(page.at(1, 2).foreground == TeletextColour::red);
    CHECK(page.at(1, 3).foreground == TeletextColour::green);
}

TEST_CASE("Each alpha colour code gives its colour", "[teletext][render]")
{
    const auto code = GENERATE(Catch::Generators::range(1, 8));
    const auto page = show_row(Codes{static_cast<std::uint8_t>(code), a});

    CHECK(static_cast<int>(page.at(1, 1).foreground) == code);
    CHECK_FALSE(page.at(1, 1).mosaic);
}

TEST_CASE("Flash starts after its code and steady stops it at its own position", "[teletext][render]")
{
    const auto page = show_row(Codes{0x08, a, 0x09, b});

    CHECK_FALSE(page.at(1, 0).flash);
    CHECK(page.at(1, 1).flash);
    CHECK_FALSE(page.at(1, 2).flash);
    CHECK_FALSE(page.at(1, 3).flash);
}

TEST_CASE("New background takes effect at its own position and black background undoes it", "[teletext][render]")
{
    const auto page = show_row(Codes{0x04, 0x1D, a, 0x1C, b});

    CHECK(page.at(1, 0).background == TeletextColour::black);
    CHECK(page.at(1, 1).background == TeletextColour::blue);
    CHECK(page.at(1, 1).foreground == TeletextColour::blue);
    CHECK(page.at(1, 2).background == TeletextColour::blue);
    CHECK(page.at(1, 3).background == TeletextColour::black);
    CHECK(page.at(1, 4).background == TeletextColour::black);
    CHECK(page.at(1, 4).foreground == TeletextColour::blue);
}

TEST_CASE("Mosaic colours switch to mosaics and an alpha colour switches back", "[teletext][render]")
{
    const auto page = show_row(Codes{0x11, 0x21, 0x7F, 0x41, 0x01, 0x21});

    CHECK(page.at(1, 1).mosaic);
    CHECK(page.at(1, 1).character == 0x1FB00);
    CHECK(page.at(1, 1).foreground == TeletextColour::red);
    CHECK_FALSE(page.at(1, 1).separated);
    CHECK(page.at(1, 2).mosaic);
    CHECK(page.at(1, 2).character == 0x2588);
    CHECK_FALSE(page.at(1, 3).mosaic);
    CHECK(page.at(1, 3).character == U'A');
    CHECK_FALSE(page.at(1, 5).mosaic);
    CHECK(page.at(1, 5).character == U'!');
}

TEST_CASE("Each mosaic colour code gives its colour", "[teletext][render]")
{
    const auto code = GENERATE(Catch::Generators::range(0x11, 0x18));
    const auto page = show_row(Codes{static_cast<std::uint8_t>(code), 0x21});

    CHECK(static_cast<int>(page.at(1, 1).foreground) == code - 0x10);
    CHECK(page.at(1, 1).mosaic);
}

TEST_CASE("Separated and contiguous mosaics take effect at their own position", "[teletext][render]")
{
    const auto page = show_row(Codes{0x11, 0x1A, 0x21, 0x19, 0x21});

    CHECK(page.at(1, 2).separated);
    CHECK_FALSE(page.at(1, 4).separated);
    CHECK(page.at(1, 2).mosaic);
}

TEST_CASE("Hold mosaics shows the last mosaic in place of each control and releases after its code", "[teletext][render]")
{
    const auto page = show_row(Codes{0x11, 0x21, 0x1E, 0x13, 0x1F, 0x12});

    CHECK_FALSE(page.at(1, 0).mosaic);
    CHECK(page.at(1, 1).character == 0x1FB00);
    for (std::size_t column = 2; column <= 4; ++column) {
        CHECK(page.at(1, column).mosaic);
        CHECK(page.at(1, column).character == 0x1FB00);
    }
    CHECK(page.at(1, 3).foreground == TeletextColour::red);
    CHECK(page.at(1, 4).foreground == TeletextColour::yellow);
    CHECK_FALSE(page.at(1, 5).mosaic);
    CHECK(page.at(1, 5).character == U' ');
}

TEST_CASE("The held mosaic is forgotten when the row switches to alpha", "[teletext][render]")
{
    const auto page = show_row(Codes{0x11, 0x21, 0x1E, 0x01, 0x11, 0x13});

    CHECK(page.at(1, 3).mosaic);
    CHECK_FALSE(page.at(1, 4).mosaic);
    CHECK_FALSE(page.at(1, 5).mosaic);
    CHECK(page.at(1, 5).character == U' ');
}

TEST_CASE("The held mosaic keeps the form it had when it was sent", "[teletext][render]")
{
    const auto page = show_row(Codes{0x11, 0x1A, 0x21, 0x19, 0x1E});

    CHECK(page.at(1, 4).mosaic);
    CHECK(page.at(1, 4).separated);
    CHECK(page.at(1, 4).character == 0x1FB00);
}

TEST_CASE("Hold mosaics does not outlast its row and does nothing outside mosaics", "[teletext][render]")
{
    auto content = build.content(build.plain_header());
    content.rows[1] = build.text(Codes{0x11, 0x21, 0x1E});
    content.rows[2] = build.text(Codes{0x1E, a, 0x11});
    TeletextRenderStats stats;

    const auto page = renderer.render(content, stats);

    CHECK_FALSE(page.at(2, 0).mosaic);
    CHECK(page.at(2, 0).character == U' ');
    CHECK_FALSE(page.at(2, 2).mosaic);
}

TEST_CASE("Conceal hides from its own position until a colour code", "[teletext][render]")
{
    const auto page = show_row(Codes{0x18, a, 0x03, b});

    CHECK(page.at(1, 0).concealed);
    CHECK(page.at(1, 1).concealed);
    CHECK(page.at(1, 2).concealed);
    CHECK_FALSE(page.at(1, 3).concealed);
}

TEST_CASE("A start box sent twice opens the box after the second code and an end box closes it", "[teletext][render]")
{
    const auto page = show_row(Codes{0x0B, 0x0B, a, 0x0A, b});

    CHECK_FALSE(page.at(1, 0).boxed);
    CHECK_FALSE(page.at(1, 1).boxed);
    CHECK(page.at(1, 2).boxed);
    CHECK(page.at(1, 3).boxed);
    CHECK_FALSE(page.at(1, 4).boxed);
}

TEST_CASE("A start box sent once, or twice with a character between, opens no box", "[teletext][render]")
{
    const auto once = show_row(Codes{0x0B, a, b});
    const auto apart = show_row(Codes{0x0B, a, 0x0B, b});

    for (std::size_t column = 0; column < 4; ++column) {
        CHECK_FALSE(once.at(1, column).boxed);
        CHECK_FALSE(apart.at(1, column).boxed);
    }
}

TEST_CASE("A third start box in a row keeps the box open", "[teletext][render]")
{
    const auto page = show_row(Codes{0x0B, 0x0B, 0x0B, a});

    CHECK(page.at(1, 3).boxed);
}

TEST_CASE("A box ends with its row", "[teletext][render]")
{
    const auto page = show_row(Codes{0x0B, 0x0B, a});

    CHECK(page.at(2, 0).boxed == false);
}
TEST_CASE("Double height stretches the characters after its code and the row below shows their lower half", "[teletext][render]")
{
    auto content = build.content(build.plain_header());
    content.rows[5] = build.text(Codes{0x0D, a, b});
    content.rows[6] = build.text("IGNORED");
    content.rows[7] = build.text("kept");
    TeletextRenderStats stats;

    const auto page = renderer.render(content, stats);

    CHECK(page.at(5, 0).size == CellSize::normal);
    CHECK(page.at(5, 1).size == CellSize::double_height);
    CHECK(page.at(5, 2).size == CellSize::double_height);
    CHECK(page.at(5, 20).size == CellSize::double_height);
    CHECK(page.at(6, 0) == TeletextCell{});
    CHECK(page.at(6, 1).size == CellSize::double_height_lower);
    CHECK(page.at(6, 1).character == U'A');
    CHECK(page.at(6, 2).character == U'B');
    CHECK(page.at(7, 0).character == U'k');
    CHECK(stats.rows_under_double_height == 1);
}

TEST_CASE("Normal size ends double height at its own position", "[teletext][render]")
{
    auto content = build.content(build.plain_header());
    content.rows[5] = build.text(Codes{0x0D, a, 0x0C, b});
    TeletextRenderStats stats;

    const auto page = renderer.render(content, stats);

    CHECK(page.at(5, 1).size == CellSize::double_height);
    CHECK(page.at(5, 2).size == CellSize::normal);
    CHECK(page.at(5, 3).size == CellSize::normal);
    CHECK(page.at(6, 1).size == CellSize::double_height_lower);
    CHECK(page.at(6, 3).size == CellSize::normal);
    CHECK(page.at(6, 3).character == U' ');
    CHECK(stats.rows_under_double_height == 0);
}

TEST_CASE("Under double height the cells of normal characters keep only their background", "[teletext][render]")
{
    auto content = build.content(build.plain_header());
    content.rows[5] = build.text(Codes{0x04, 0x1D, a, 0x0D, b});

    TeletextRenderStats stats;
    const auto page = renderer.render(content, stats);

    CHECK(page.at(6, 2).size == CellSize::normal);
    CHECK(page.at(6, 2).character == U' ');
    CHECK(page.at(6, 2).background == TeletextColour::blue);
    CHECK(page.at(6, 4).size == CellSize::double_height_lower);
    CHECK(page.at(6, 4).background == TeletextColour::blue);
    CHECK(page.at(6, 4).character == U'B');
}

TEST_CASE("Double height on the last row has no row below to take", "[teletext][render]")
{
    const auto page = show_row(Codes{0x0D, a}, 24);

    CHECK(page.at(24, 1).size == CellSize::double_height);
}

TEST_CASE("A switch to a second character set is counted and nothing else changes", "[teletext][render]")
{
    TeletextRenderStats stats;
    const auto page = show_row(Codes{0x1B, a}, stats);

    CHECK(stats.ignored_escapes == 1);
    CHECK(page.at(1, 1).character == U'A');
    CHECK(page.at(1, 1).foreground == TeletextColour::white);
}

TEST_CASE("The attributes that levels 1 and 1.5 do not answer change nothing", "[teletext][render]")
{
    const auto page = show_row(Codes{0x00, a, 0x10, b, 0x0E, 'C', 0x0F, 'D'});

    for (const std::size_t column : {1U, 3U, 5U, 7U}) {
        CHECK(page.at(1, column).foreground == TeletextColour::white);
        CHECK_FALSE(page.at(1, column).mosaic);
        CHECK(page.at(1, column).size == CellSize::normal);
    }
    for (const std::size_t column : {0U, 2U, 4U, 6U}) { CHECK(page.at(1, column).character == U' '); }
    CHECK(page.at(1, 7).character == U'D');
}

TEST_CASE("A byte with wrong parity is a space and is counted, and it is not a control", "[teletext][render]")
{
    auto content = build.content(build.plain_header());
    auto row = build.text("AB");
    row[0] = 0x41;
    row[1] = 0x81;
    row[2] = build.text(Codes{a})[0];
    content.rows[1] = row;
    TeletextRenderStats stats;

    const auto page = renderer.render(content, stats);

    CHECK(page.at(1, 0).character == U' ');
    CHECK(page.at(1, 1).character == U' ');
    CHECK(page.at(1, 2).foreground == TeletextColour::white);
    CHECK(page.at(1, 2).character == U'A');
    CHECK(stats.parity_errors == 2);
}

TEST_CASE("The national option bits of the header choose the sub-set", "[teletext][render]")
{
    struct Case {
        std::uint8_t option;
        char32_t at_hash;
        char32_t at_bracket;
    };
    const auto each = GENERATE(Case{0, 0x00A3, 0x2190}, Case{1, U'#', 0x00C4}, Case{2, U'#', 0x00C4}, Case{3, 0x00A3, 0x00B0},
        Case{4, 0x00E9, 0x00EB}, Case{5, 0x00E7, 0x00E1}, Case{6, U'#', 0x0165});
    INFO(static_cast<int>(each.option));
    TeletextRenderStats stats;
    const auto page = show_row(Codes{'#', '['}, stats, 1, each.option);

    CHECK(page.at(1, 0).character == each.at_hash);
    CHECK(page.at(1, 1).character == each.at_bracket);
    CHECK(stats.unsupported_character_sets == 0);
}

TEST_CASE("A reserved option falls back to the English sub-set and is counted", "[teletext][render]")
{
    TeletextRenderStats stats;
    const auto page = show_row(Codes{'#'}, stats, 1, 7);

    CHECK(page.at(1, 0).character == 0x00A3);
    CHECK(stats.unsupported_character_sets == 1);
}

TEST_CASE("A designation of default sets wins over the option bits of the header", "[teletext][render]")
{
    auto content = build.content(build.plain_header(1, 0, 0));
    content.rows[1] = build.text(Codes{0x24});
    content.designation = 1U << 3;
    TeletextRenderStats stats;

    const auto polish = renderer.render(content, stats);
    content.designation = 4U << 3;
    const auto cyrillic = renderer.render(content, stats);

    CHECK(polish.at(1, 0).character == 0x0144);
    CHECK(cyrillic.at(1, 0).character == U'$');
    CHECK(stats.unsupported_character_sets == 1);
}

TEST_CASE("A designation gives the group of the sets and the header gives the national option", "[teletext][render]")
{
    // Option 3 is Italian: C12 0, C13 1, C14 1. The designation carries the same bits in either order, as 3 or as 6.
    struct Case {
        std::uint8_t designation;
        char32_t at_hash;
    };
    const auto each = GENERATE(Case{(0U << 3) | 3U, 0x00A3}, Case{(0U << 3) | 6U, 0x00A3}, Case{(1U << 3) | 3U, 0x00A3});
    INFO(static_cast<int>(each.designation));
    auto content = build.content(build.plain_header(1, 0, 3));
    content.rows[1] = build.text(Codes{'#'});
    content.designation = each.designation;
    TeletextRenderStats stats;

    const auto page = renderer.render(content, stats);

    CHECK(page.at(1, 0).character == each.at_hash);
    CHECK(stats.unsupported_character_sets == 0);
}

TEST_CASE("A header option that names no Latin sub-set in the group leaves the designation as it was read", "[teletext][render]")
{
    // Option 7 of the header is reserved in group 0; the designation names option 3, Italian.
    auto content = build.content(build.plain_header(1, 0, 7));
    content.rows[1] = build.text(Codes{'#'});
    content.designation = (0U << 3) | 3U;
    TeletextRenderStats stats;

    const auto page = renderer.render(content, stats);

    CHECK(page.at(1, 0).character == 0x00A3);
    CHECK(stats.unsupported_character_sets == 0);
}

TEST_CASE("A packet X/26 puts a letter with a mark at a position and keeps the attributes of the cell", "[teletext][render]")
{
    auto content = build.content(build.plain_header());
    content.rows[1] = build.text(Codes{0x01, 'x', 'x', 'x', 'x', 'x', 'x'});
    content.enhancements[0] = build.enhancement_data(0, {build.triplet(41, 0x04, 0), build.triplet(5, 0x11, 'e'), build.triplet(63, 0x1F, 0)});
    TeletextRenderStats stats;

    const auto page = renderer.render(content, stats);

    CHECK(page.at(1, 5).character == U'e');
    CHECK(page.at(1, 5).combining == 0x0300);
    CHECK(page.at(1, 5).foreground == TeletextColour::red);
    CHECK(page.at(1, 4).combining == 0);
    CHECK(stats.ignored_triplets == 0);
}

TEST_CASE("Every mark of column 4 reaches the cell as its combining character", "[teletext][render]")
{
    const auto mark = GENERATE(Catch::Generators::range(1, 16));
    auto content = build.content(build.plain_header());
    content.enhancements[0] = build.enhancement_data(0, {build.triplet(41, 0x04, 0), build.triplet(0, 0x10U + static_cast<unsigned>(mark), 'a')});
    TeletextRenderStats stats;

    const auto page = renderer.render(content, stats);

    CHECK(page.at(1, 0).character == U'a');
    const std::array<char32_t, 16> expected{0, 0x0300, 0x0301, 0x0302, 0x0303, 0x0304, 0x0306, 0x0307, 0x0308, 0, 0x030A, 0x0327, 0x0332,
        0x030B, 0x0328, 0x030C};
    CHECK(page.at(1, 0).combining == expected[static_cast<std::size_t>(mark)]);
}

TEST_CASE("A G2 character, a plain G0 character and the at sign rule", "[teletext][render]")
{
    auto content = build.content(build.plain_header());
    content.enhancements[0] = build.enhancement_data(0, {build.triplet(43, 0x04, 0), build.triplet(7, 0x0F, 0x23), build.triplet(8, 0x0F, 0x56),
        build.triplet(9, 0x10, 'a'), build.triplet(10, 0x10, 0x2A), build.triplet(11, 0x11, 0x2A), build.triplet(12, 0x10, 0x24)});
    TeletextRenderStats stats;

    const auto page = renderer.render(content, stats);

    CHECK(page.at(3, 7).character == 0x00A3);
    CHECK(page.at(3, 8).character == 0x20AC);
    CHECK(page.at(3, 9).character == U'a');
    CHECK(page.at(3, 9).combining == 0);
    CHECK(page.at(3, 10).character == U'@');
    CHECK(page.at(3, 11).character == U'*');
    CHECK(page.at(3, 11).combining == 0x0300);
    CHECK(page.at(3, 12).character == 0x00A4);
}

TEST_CASE("A packet X/26 overwrites a mosaic with an alpha character", "[teletext][render]")
{
    auto content = build.content(build.plain_header());
    content.rows[1] = build.text(Codes{0x11, 0x21, 0x21});
    content.enhancements[0] = build.enhancement_data(0, {build.triplet(41, 0x04, 0), build.triplet(1, 0x10, 'a')});
    TeletextRenderStats stats;

    const auto page = renderer.render(content, stats);

    CHECK_FALSE(page.at(1, 1).mosaic);
    CHECK(page.at(1, 1).character == U'a');
    CHECK(page.at(1, 1).foreground == TeletextColour::red);
    CHECK(page.at(1, 2).mosaic);
}

TEST_CASE("The termination marker ends the enhancement", "[teletext][render]")
{
    auto content = build.content(build.plain_header());
    content.enhancements[0] = build.enhancement_data(0, {build.triplet(41, 0x04, 0), build.triplet(3, 0x10, 'a'), build.triplet(63, 0x1F, 0),
        build.triplet(4, 0x10, 'b')});
    content.enhancements[1] = build.enhancement_data(1, {build.triplet(5, 0x10, 'c')});
    TeletextRenderStats stats;

    const auto page = renderer.render(content, stats);

    CHECK(page.at(1, 3).character == U'a');
    CHECK(page.at(1, 4).character == U' ');
    CHECK(page.at(1, 5).character == U' ');
}

TEST_CASE("Address display row 0 moves to row 0 and the address 40 is row 24", "[teletext][render]")
{
    auto content = build.content(build.plain_header());
    content.enhancements[0] = build.enhancement_data(0, {build.triplet(63, 0x07, 0), build.triplet(10, 0x10, 'X'), build.triplet(40, 0x04, 0),
        build.triplet(2, 0x10, 'Z'), build.triplet(63, 0x04, 0), build.triplet(3, 0x10, 'Y')});
    TeletextRenderStats stats;

    const auto page = renderer.render(content, stats);

    CHECK(page.at(0, 10).character == U'X');
    CHECK(page.at(24, 2).character == U'Z');
    CHECK(page.at(23, 3).character == U'Y');
}

TEST_CASE("Packets X/26 are read in the order of their designation codes and stop at the first one missing", "[teletext][render]")
{
    auto content = build.content(build.plain_header());
    std::vector<std::uint32_t> full{build.triplet(41, 0x04, 0)};
    for (unsigned column = 0; column < 12; ++column) { full.push_back(build.triplet(column, 0x10, 'a' + column)); }
    content.enhancements[0] = build.enhancement_data(0, full);
    content.enhancements[1] = build.enhancement_data(1, {build.triplet(20, 0x10, 'm'), build.triplet(63, 0x1F, 0)});
    content.enhancements[3] = build.enhancement_data(3, {build.triplet(21, 0x10, 'n'), build.triplet(63, 0x1F, 0)});
    TeletextRenderStats stats;

    const auto page = renderer.render(content, stats);

    CHECK(page.at(1, 11).character == U'l');
    CHECK(page.at(1, 20).character == U'm');
    CHECK(page.at(1, 21).character == U' ');
}

TEST_CASE("A triplet with two wrong bits is counted and the others are still applied", "[teletext][render]")
{
    auto content = build.content(build.plain_header());
    auto data = build.enhancement_data(0, {build.triplet(41, 0x04, 0), build.triplet(1, 0x10, 'a'), build.triplet(2, 0x10, 'b'), build.triplet(63, 0x1F, 0)});
    data[4] ^= 0x03;
    content.enhancements[0] = data;
    TeletextRenderStats stats;

    const auto page = renderer.render(content, stats);

    CHECK(page.at(1, 1).character == U' ');
    CHECK(page.at(1, 2).character == U'b');
    CHECK(stats.triplet_errors == 1);
}

TEST_CASE("A triplet with one wrong bit is mended", "[teletext][render]")
{
    auto content = build.content(build.plain_header());
    auto data = build.enhancement_data(0, {build.triplet(41, 0x04, 0), build.triplet(1, 0x10, 'a'), build.triplet(63, 0x1F, 0)});
    data[4] ^= 0x01;
    content.enhancements[0] = data;
    TeletextRenderStats stats;

    const auto page = renderer.render(content, stats);

    CHECK(page.at(1, 1).character == U'a');
    CHECK(stats.triplet_errors == 0);
}

TEST_CASE("A triplet of a function this decoder does not carry out is counted", "[teletext][render]")
{
    auto content = build.content(build.plain_header());
    content.enhancements[0] = build.enhancement_data(0, {build.triplet(40, 0x00, 0), build.triplet(41, 0x01, 0), build.triplet(45, 0x07, 0),
        build.triplet(3, 0x00, 0), build.triplet(3, 0x01, 'a'), build.triplet(3, 0x08, 0), build.triplet(50, 0x10, 0), build.triplet(63, 0x1F, 0)});
    TeletextRenderStats stats;

    static_cast<void>(renderer.render(content, stats));

    CHECK(stats.ignored_triplets == 7);
}

TEST_CASE("A character code under 0x20 only moves the column", "[teletext][render]")
{
    auto content = build.content(build.plain_header());
    content.enhancements[0] = build.enhancement_data(0, {build.triplet(41, 0x04, 0), build.triplet(5, 0x10, 0x05), build.triplet(6, 0x0F, 0x1F),
        build.triplet(63, 0x1F, 0)});
    TeletextRenderStats stats;

    const auto page = renderer.render(content, stats);

    CHECK(page.at(1, 5) == TeletextCell{});
    CHECK(page.at(1, 6) == TeletextCell{});
    CHECK(stats.ignored_triplets == 0);
}

TEST_CASE("Without a Latin G2 set a G2 triplet is counted and a G0 character is still placed", "[teletext][render]")
{
    auto content = build.content(build.plain_header());
    content.designation = 8U << 3;
    content.enhancements[0] = build.enhancement_data(0, {build.triplet(41, 0x04, 0), build.triplet(1, 0x0F, 0x23), build.triplet(2, 0x11, 'a'),
        build.triplet(63, 0x1F, 0)});
    TeletextRenderStats stats;

    const auto page = renderer.render(content, stats);

    CHECK(page.at(1, 1).character == U' ');
    CHECK(page.at(1, 2).character == U'a');
    CHECK(stats.ignored_triplets == 1);
}

TEST_CASE("A page with no packet X/26 is its Level 1 text", "[teletext][render]")
{
    TeletextRenderStats stats;
    const auto page = show_row(Codes{'a'}, stats);

    CHECK(page.at(1, 0).character == U'a');
    CHECK(stats.triplet_errors == 0);
    CHECK(stats.ignored_triplets == 0);
}

TEST_CASE("A cell or a row outside the grid of a page is a violated precondition, and the last ones are inside", "[teletext][page][precondition]")
{
    TeletextPage page(TeletextPageHeader{});
    const TeletextPage& read = page;
    CHECK_NOTHROW(page.at(TeletextPage::rows - 1, TeletextPage::columns - 1));
    CHECK_NOTHROW(read.row(TeletextPage::rows - 1));
    const qvn::testing::PreconditionTrap trap;

    CHECK_THROWS_AS(page.at(TeletextPage::rows, 0), qvn::testing::PreconditionViolation);
    CHECK_THROWS_AS(page.at(0, TeletextPage::columns), qvn::testing::PreconditionViolation);
    CHECK_THROWS_AS(read.at(TeletextPage::rows, 0), qvn::testing::PreconditionViolation);
    CHECK_THROWS_AS(read.at(0, TeletextPage::columns), qvn::testing::PreconditionViolation);
    CHECK_THROWS_AS(read.row(TeletextPage::rows), qvn::testing::PreconditionViolation);
    CHECK_THROWS_AS(read.has_double_height(TeletextPage::rows), qvn::testing::PreconditionViolation);
}
