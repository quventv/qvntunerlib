#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "application/teletext/page_lookup.hpp"
#include "cabi/handles.hpp"
#include "cabi/teletext_sink.hpp"
#include "qvntuner/qvntuner.h"

namespace {

using qvntuner::TeletextAddress;

/// @brief Makes the address of a page.
/// @param magazine The magazine, 1 to 8.
/// @param page The page number.
/// @return The address.
TeletextAddress address_of(std::uint8_t magazine, std::uint8_t page)
{
    return TeletextAddress::from_parts(magazine, page).value();
}

/// @brief Makes a page whose corners and flags are all different, so that a record that mixes two of them shows.
qvn_teletext_page make_marked_page()
{
    qvn_teletext_page held{qvntuner::TeletextPage{.address = address_of(8, 0xA5), .subcode = 0x3F7F,
        .pts = 90'000, .flags = {true, true, true, true, true, true, true, true}, .national_option = 5, .cells = {}}};
    auto& cells = held.page.cells;
    cells[0][0] = {U'A', U'\u0301', qvntuner::TeletextColour::red, qvntuner::TeletextColour::blue, qvntuner::TeletextCellFlags::flashing};
    cells[0][39] = {U'B', 0, qvntuner::TeletextColour::white, qvntuner::TeletextColour::black, qvntuner::TeletextCellFlags::mosaic | qvntuner::TeletextCellFlags::boxed};
    cells[24][0] = {U'\u00E8', 0, qvntuner::TeletextColour::cyan, qvntuner::TeletextColour::magenta, qvntuner::TeletextCellFlags::double_height_lower};
    cells[24][39] = {U'Z', 0, qvntuner::TeletextColour::green, qvntuner::TeletextColour::yellow, qvntuner::TeletextCellFlags::concealed};
    return held;
}

/// @brief The page every case reads, built once; a case that changes a page changes a copy.
const qvn_teletext_page& marked_page()
{
    static const qvn_teletext_page shared = make_marked_page();
    return shared;
}

/// @brief Keeps a copy of what a subscription's function was given.
struct Heard {
    /// @brief The events, in order.
    std::vector<qvn_teletext_event> events;
    /// @brief The lines of each event, copied.
    std::vector<std::vector<std::string>> lines;
    /// @brief Whether the lines of each event ended in a null pointer.
    std::vector<bool> terminated;

    /// @brief The function the library calls.
    /// @param user The `Heard` of the case.
    /// @param event The record, valid during the call only.
    static void take(void* user, const qvn_teletext_event* event)
    {
        auto& heard = *static_cast<Heard*>(user);
        heard.events.push_back(*event);
        std::vector<std::string> copied;
        for (std::uint32_t at = 0; at < event->line_count; ++at) { copied.emplace_back(event->lines[at]); }
        heard.lines.push_back(std::move(copied));
        heard.terminated.push_back(event->lines == nullptr || event->lines[event->line_count] == nullptr);
    }
};

} // namespace

TEST_CASE("Each flag of a teletext header sets its own bit and no other", "[cabi][teletext]")
{
    using Flags = qvntuner::TeletextHeaderFlags;
    const std::array<std::pair<bool Flags::*, std::uint32_t>, 8> flags{{
        {&Flags::erase, QVN_TELETEXT_HEADER_ERASE}, {&Flags::newsflash, QVN_TELETEXT_HEADER_NEWSFLASH}, {&Flags::subtitle, QVN_TELETEXT_HEADER_SUBTITLE},
        {&Flags::suppress_header, QVN_TELETEXT_HEADER_SUPPRESS_HEADER}, {&Flags::update, QVN_TELETEXT_HEADER_UPDATE},
        {&Flags::interrupted, QVN_TELETEXT_HEADER_INTERRUPTED}, {&Flags::inhibit_display, QVN_TELETEXT_HEADER_INHIBIT_DISPLAY},
        {&Flags::serial, QVN_TELETEXT_HEADER_SERIAL}}};
    std::uint32_t seen = 0;
    for (const auto& [member, bit] : flags) {
        auto held = marked_page();
        held.page.flags = {};
        held.page.flags.*member = true;
        qvn_teletext_info info{};
        info.struct_size = sizeof info;
        REQUIRE(qvn_teletext_page_info(&held, &info) == QVN_STATUS_OK);
        CHECK(info.header_flags == bit);
        CHECK((seen & bit) == 0);
        seen |= bit;
    }
    CHECK(seen == 0xFFU);
    auto none = marked_page();
    none.page.flags = {};
    qvn_teletext_info info{};
    info.struct_size = sizeof info;
    REQUIRE(qvn_teletext_page_info(&none, &info) == QVN_STATUS_OK);
    CHECK(info.header_flags == 0);
}

TEST_CASE("The header of a teletext page carries every control bit and the time stamp", "[cabi][teletext]")
{
    auto changed = marked_page();
    const auto* const page = &marked_page();
    qvn_teletext_info info{};
    info.struct_size = sizeof info;
    REQUIRE(qvn_teletext_page_info(page, &info) == QVN_STATUS_OK);
    CHECK(info.address == QVN_TELETEXT_ADDRESS(8, 0xA5));
    CHECK(info.subcode == 0x3F7F);
    CHECK(info.national_option == 5);
    CHECK(info.has_pts == 1);
    CHECK(info.pts == 90'000);
    const std::uint32_t every_bit = QVN_TELETEXT_HEADER_ERASE | QVN_TELETEXT_HEADER_NEWSFLASH | QVN_TELETEXT_HEADER_SUBTITLE
        | QVN_TELETEXT_HEADER_SUPPRESS_HEADER | QVN_TELETEXT_HEADER_UPDATE | QVN_TELETEXT_HEADER_INTERRUPTED
        | QVN_TELETEXT_HEADER_INHIBIT_DISPLAY | QVN_TELETEXT_HEADER_SERIAL;
    CHECK(info.header_flags == every_bit);

    changed.page.pts.reset();
    changed.page.flags = {};
    changed.page.flags.update = true;
    REQUIRE(qvn_teletext_page_info(&changed, &info) == QVN_STATUS_OK);
    CHECK(info.has_pts == 0);
    CHECK(info.header_flags == QVN_TELETEXT_HEADER_UPDATE);

    qvn_teletext_info too_small{};
    too_small.struct_size = 31;
    CHECK(qvn_teletext_page_info(page, &too_small) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_teletext_page_info(nullptr, &info) == QVN_STATUS_INVALID_ARGUMENT);
}

TEST_CASE("A cell of a teletext page is read by row and column and the edges are refused", "[cabi][teletext]")
{
    const auto* const page = &marked_page();
    qvn_teletext_cell cell{};
    cell.struct_size = sizeof cell;
    REQUIRE(qvn_teletext_page_cell(page, 0, 0, &cell) == QVN_STATUS_OK);
    CHECK(cell.character == U'A');
    CHECK(cell.combining == U'́');
    CHECK(cell.foreground == 1);
    CHECK(cell.background == 4);
    CHECK(cell.flags == QVN_TELETEXT_CELL_FLASHING);
    REQUIRE(qvn_teletext_page_cell(page, 0, 39, &cell) == QVN_STATUS_OK);
    CHECK(cell.flags == (QVN_TELETEXT_CELL_MOSAIC | QVN_TELETEXT_CELL_BOXED));
    REQUIRE(qvn_teletext_page_cell(page, 24, 0, &cell) == QVN_STATUS_OK);
    CHECK(cell.character == 0xE8);
    CHECK(cell.foreground == 6);
    CHECK(cell.background == 5);
    CHECK(cell.flags == QVN_TELETEXT_CELL_DOUBLE_HEIGHT_LOWER);
    REQUIRE(qvn_teletext_page_cell(page, 24, 39, &cell) == QVN_STATUS_OK);
    CHECK(cell.character == U'Z');
    CHECK(cell.flags == QVN_TELETEXT_CELL_CONCEALED);

    CHECK(qvn_teletext_page_cell(page, QVN_TELETEXT_ROWS, 0, &cell) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_teletext_page_cell(page, 0, QVN_TELETEXT_COLUMNS, &cell) == QVN_STATUS_INVALID_ARGUMENT);
    qvn_teletext_cell too_small{};
    too_small.struct_size = 23;
    CHECK(qvn_teletext_page_cell(page, 0, 0, &too_small) == QVN_STATUS_INVALID_ARGUMENT);
}

TEST_CASE("The whole grid is written row by row, as far apart as the caller's size says and no further", "[cabi][teletext]")
{
    const auto* const page = &marked_page();
    std::vector<qvn_teletext_cell> grid(QVN_TELETEXT_CELLS);
    for (auto& cell : grid) { cell.struct_size = sizeof cell; }
    REQUIRE(qvn_teletext_page_cells(page, grid.data(), grid.size()) == QVN_STATUS_OK);
    CHECK(grid[0].character == U'A');
    CHECK(grid[39].character == U'B');
    CHECK(grid[24 * 40].character == 0xE8);
    CHECK(grid[24 * 40 + 39].character == U'Z');
    CHECK(grid[41].character == U' ');
    CHECK(grid[0].struct_size == sizeof(qvn_teletext_cell));

    SECTION("a capacity below the grid is refused and nothing is written")
    {
        std::vector<qvn_teletext_cell> short_grid(QVN_TELETEXT_CELLS - 1);
        for (auto& cell : short_grid) { cell.struct_size = sizeof cell; cell.character = 0x2022; }
        CHECK(qvn_teletext_page_cells(page, short_grid.data(), short_grid.size()) == QVN_STATUS_INVALID_ARGUMENT);
        CHECK(short_grid[0].character == 0x2022);
    }
    SECTION("a first element smaller than the first version is refused")
    {
        std::vector<qvn_teletext_cell> small(QVN_TELETEXT_CELLS);
        small[0].struct_size = 20;
        CHECK(qvn_teletext_page_cells(page, small.data(), small.size()) == QVN_STATUS_INVALID_ARGUMENT);
    }
    SECTION("a caller whose elements are larger gets them that far apart with the bytes past the first version left alone")
    {
        constexpr std::size_t stride = sizeof(qvn_teletext_cell) + 8;
        std::vector<unsigned char> raw(QVN_TELETEXT_CELLS * stride, 0xAB);
        for (std::size_t at = 0; at < QVN_TELETEXT_CELLS; ++at) {
            const std::uint32_t declared = stride;
            std::memcpy(raw.data() + at * stride, &declared, sizeof declared);
        }
        REQUIRE(qvn_teletext_page_cells(page, reinterpret_cast<qvn_teletext_cell*>(raw.data()), QVN_TELETEXT_CELLS) == QVN_STATUS_OK);
        qvn_teletext_cell blank{};
        std::memcpy(&blank, raw.data() + 41 * stride, sizeof blank);
        CHECK(blank.character == U' ');
        qvn_teletext_cell corner{};
        std::memcpy(&corner, raw.data() + (24 * 40 + 39) * stride, sizeof corner);
        CHECK(corner.character == U'Z');
        CHECK(raw[(QVN_TELETEXT_CELLS - 1) * stride + sizeof(qvn_teletext_cell)] == 0xAB);
        CHECK(raw[(QVN_TELETEXT_CELLS - 1) * stride + stride - 1] == 0xAB);
    }
}

TEST_CASE("An index lists its pages with the sub-codes of each and refuses what it does not hold", "[cabi][teletext]")
{
    qvn_teletext_index index{qvntuner::TeletextIndex{.sequence = 41, .pages = {{address_of(1, 0x00), {0x0000, 0x0001, 0x3F7F}}, {address_of(8, 0xFF), {}}}}};
    CHECK(qvn_teletext_index_sequence(&index) == 41);
    CHECK(qvn_teletext_index_count(&index) == 2);
    qvn_teletext_entry entry{};
    entry.struct_size = sizeof entry;
    REQUIRE(qvn_teletext_index_get(&index, 0, &entry) == QVN_STATUS_OK);
    CHECK(entry.address == 0x100);
    CHECK(entry.subcode_count == 3);
    REQUIRE(qvn_teletext_index_get(&index, 1, &entry) == QVN_STATUS_OK);
    CHECK(entry.address == 0x8FF);
    CHECK(entry.subcode_count == 0);
    CHECK(qvn_teletext_index_get(&index, 2, &entry) == QVN_STATUS_INVALID_ARGUMENT);
    qvn_teletext_entry too_small{};
    too_small.struct_size = 15;
    CHECK(qvn_teletext_index_get(&index, 0, &too_small) == QVN_STATUS_INVALID_ARGUMENT);

    std::uint32_t subcode = 0;
    REQUIRE(qvn_teletext_index_subcode(&index, 0, 2, &subcode) == QVN_STATUS_OK);
    CHECK(subcode == 0x3F7F);
    // A refusal leaves zero behind.
    for (const auto& [page, position] : {std::pair<std::uint64_t, std::uint64_t>{0, 3}, {1, 0}, {2, 0}}) {
        subcode = 0x1234;
        CHECK(qvn_teletext_index_subcode(&index, page, position, &subcode) == QVN_STATUS_INVALID_ARGUMENT);
        CHECK(subcode == 0);
    }
    CHECK(qvn_teletext_index_subcode(&index, 0, 0, nullptr) == QVN_STATUS_INVALID_ARGUMENT);

    CHECK(qvn_teletext_index_count(nullptr) == 0);
    CHECK(qvn_teletext_index_sequence(nullptr) == 0);
    qvn_teletext_index_destroy(nullptr);
}

TEST_CASE("Each event of a teletext subscription becomes its numbered record", "[cabi][teletext][events]")
{
    Heard heard;
    qvn::cabi::TeletextCallbackSink sink(&Heard::take, &heard);
    sink.deliver({7, qvntuner::TeletextPageStored{address_of(1, 0x23), 0x0004, 99}});
    sink.deliver({9, qvntuner::TeletextCueShown{180'000, 90'000, {"Prima riga", "Seconda"}}});
    sink.deliver({10, qvntuner::TeletextMissed{65}});
    for (const auto reason : {qvntuner::TeletextEndReason::source_ended, qvntuner::TeletextEndReason::too_slow, qvntuner::TeletextEndReason::silent,
             qvntuner::TeletextEndReason::stopped, qvntuner::TeletextEndReason::failed}) {
        sink.deliver({11, qvntuner::TeletextEnded{reason}});
    }
    REQUIRE(heard.events.size() == 8);
    const auto& stored = heard.events[0];
    CHECK(stored.struct_size == sizeof(qvn_teletext_event));
    CHECK(stored.kind == QVN_TELETEXT_EVENT_PAGE_STORED);
    CHECK(stored.address == 0x123);
    CHECK(stored.subcode == 4);
    CHECK(stored.sequence == 99);
    CHECK(stored.event_sequence == 7);
    CHECK(stored.lines == nullptr);
    const auto& cue = heard.events[1];
    CHECK(cue.kind == QVN_TELETEXT_EVENT_CUE);
    CHECK(cue.line_count == 2);
    CHECK(cue.start_ticks == 180'000);
    CHECK(cue.duration_ticks == 90'000);
    CHECK(cue.event_sequence == 9);
    CHECK(heard.lines[1] == std::vector<std::string>{"Prima riga", "Seconda"});
    CHECK(std::ranges::all_of(heard.terminated, [](bool each) { return each; }));
    const auto& missed = heard.events[2];
    CHECK(missed.kind == QVN_TELETEXT_EVENT_MISSED);
    CHECK(missed.missed == 65);
    CHECK(missed.event_sequence == 10);
    const std::array<std::uint32_t, 5> reasons{QVN_TELETEXT_END_SOURCE_ENDED, QVN_TELETEXT_END_TOO_SLOW, QVN_TELETEXT_END_SILENT,
        QVN_TELETEXT_END_STOPPED, QVN_TELETEXT_END_FAILED};
    for (std::size_t at = 0; at < reasons.size(); ++at) {
        CHECK(heard.events[3 + at].kind == QVN_TELETEXT_EVENT_ENDED);
        CHECK(heard.events[3 + at].end_reason == reasons[at]);
    }
}

TEST_CASE("An address of a teletext page is made from its parts or its label, and every address reads back as itself", "[teletext][address]")
{
    for (unsigned magazine = 1; magazine <= 8; ++magazine) {
        for (unsigned page = 0; page <= 0xFF; ++page) {
            const auto made = TeletextAddress::from_parts(static_cast<std::uint8_t>(magazine), static_cast<std::uint8_t>(page));
            REQUIRE(made);
            CHECK(made->magazine() == magazine);
            CHECK(made->page() == page);
            const auto label = made->label();
            const auto read = TeletextAddress::from_label(std::string_view(label.data(), label.size()));
            REQUIRE(read);
            CHECK(*read == *made);
        }
    }
    CHECK(TeletextAddress::from_label("100")->label() == std::array<char, 3>{'1', '0', '0'});
    CHECK(TeletextAddress::from_label("8A5")->label() == std::array<char, 3>{'8', 'a', '5'});
    CHECK(*TeletextAddress::from_label("8A5") == *TeletextAddress::from_label("8a5"));
    CHECK_FALSE(TeletextAddress::from_parts(0, 0));
    CHECK_FALSE(TeletextAddress::from_parts(9, 0));
    CHECK_FALSE(TeletextAddress::from_parts(255, 255));
    for (const char* refused : {"", "1", "10", "1000", "900", "000", "9ff", "0aa", "1g0", "10g", " 10", "10 ", "1.0", "-10", "+10"}) {
        CHECK_FALSE(TeletextAddress::from_label(refused));
    }
    // A zero byte is part of the text.
    CHECK_FALSE(TeletextAddress::from_label(std::string_view("1\0 0", 4)));
    CHECK_FALSE(TeletextAddress::from_label(std::string_view("10\0", 3)));
    CHECK_FALSE(TeletextAddress::from_label(std::string_view("\0\0\0", 3)));
}

TEST_CASE("Each colour and each flag of a cell is the constant of the header, whatever else the cell holds", "[cabi][teletext]")
{
    using qvntuner::TeletextCellFlags;
    using qvntuner::TeletextColour;
    const std::array<std::pair<TeletextColour, std::uint32_t>, 8> colours{{{TeletextColour::black, QVN_TELETEXT_COLOUR_BLACK},
        {TeletextColour::red, QVN_TELETEXT_COLOUR_RED}, {TeletextColour::green, QVN_TELETEXT_COLOUR_GREEN},
        {TeletextColour::yellow, QVN_TELETEXT_COLOUR_YELLOW}, {TeletextColour::blue, QVN_TELETEXT_COLOUR_BLUE},
        {TeletextColour::magenta, QVN_TELETEXT_COLOUR_MAGENTA}, {TeletextColour::cyan, QVN_TELETEXT_COLOUR_CYAN},
        {TeletextColour::white, QVN_TELETEXT_COLOUR_WHITE}}};
    const std::array<std::pair<TeletextCellFlags, std::uint32_t>, 7> flags{{{TeletextCellFlags::flashing, QVN_TELETEXT_CELL_FLASHING},
        {TeletextCellFlags::boxed, QVN_TELETEXT_CELL_BOXED}, {TeletextCellFlags::concealed, QVN_TELETEXT_CELL_CONCEALED},
        {TeletextCellFlags::mosaic, QVN_TELETEXT_CELL_MOSAIC}, {TeletextCellFlags::separated_mosaic, QVN_TELETEXT_CELL_SEPARATED_MOSAIC},
        {TeletextCellFlags::double_height_upper, QVN_TELETEXT_CELL_DOUBLE_HEIGHT_UPPER},
        {TeletextCellFlags::double_height_lower, QVN_TELETEXT_CELL_DOUBLE_HEIGHT_LOWER}}};
    auto held = marked_page();
    // Each cell differs in colours and flag from its neighbours.
    for (std::size_t at = 0; at < colours.size(); ++at) {
        held.page.cells[1][at] = {U'x', 0, colours[at].first, colours[(at + 3) % colours.size()].first, flags[at % flags.size()].first};
    }
    for (std::size_t at = 0; at < colours.size(); ++at) {
        qvn_teletext_cell cell{};
        cell.struct_size = sizeof cell;
        REQUIRE(qvn_teletext_page_cell(&held, 1, static_cast<std::uint32_t>(at), &cell) == QVN_STATUS_OK);
        CHECK(cell.foreground == colours[at].second);
        CHECK(cell.background == colours[(at + 3) % colours.size()].second);
        CHECK(cell.flags == flags[at % flags.size()].second);
    }
    // Every flag together comes out as every constant together.
    auto all = TeletextCellFlags::none;
    std::uint32_t every = 0;
    for (const auto& [flag, constant] : flags) {
        all = all | flag;
        every |= constant;
    }
    held.page.cells[2][0].flags = all;
    qvn_teletext_cell cell{};
    cell.struct_size = sizeof cell;
    REQUIRE(qvn_teletext_page_cell(&held, 2, 0, &cell) == QVN_STATUS_OK);
    CHECK(cell.flags == every);
}

// The header states the wait the library allows.
static_assert(QVN_TELETEXT_LONGEST_WAIT_MS == qvn::application::teletext::TeletextPageLookup::longest_wait.count());
static_assert(QVN_TELETEXT_LAST_SUBCODE == qvn::application::teletext::TeletextPageKey::last_subcode);
