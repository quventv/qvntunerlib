#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>

#include "../support/present.hpp"
#include "../support/recording_diagnostics.hpp"
#include "application/teletext/page_assembler.hpp"
#include "teletext_page_builder.hpp"

using namespace qvn;
using namespace qvn::application::teletext;
using Controls = testing::TeletextPageBuilder::Controls;

namespace {

/// @brief Makes the packets.
const testing::TeletextPageBuilder build{};

/// @brief Holds an assembler with the sink and the counts it reports to.
struct Rig {
    Rig() = default;
    Rig(const Rig&) = delete;
    Rig& operator=(const Rig&) = delete;

    /// @brief Gives a packet to the assembler.
    /// @param packet The packet.
    void feed(const TeletextPacket& packet) { assembler.packet(packet); }

    /// @brief Takes the pages.
    testing::CollectingPageSink sink;
    /// @brief The counts of the assembly.
    TeletextAssemblyStats assembly;
    /// @brief The counts of the rendering.
    TeletextRenderStats rendering;
    /// @brief Takes the lines of the assembler.
    testing::RecordingDiagnostics diagnostics;
    /// @brief The assembler under test.
    TeletextPageAssembler assembler{sink, assembly, rendering, diagnostics};
};

/// @brief The character the national option sets are read at.
constexpr std::uint8_t brace = '{';

} // namespace

TEST_CASE("A page runs from its header to the next header of its magazine", "[teletext][assembler]")
{
    Rig rig;
    rig.feed(build.header(1, 0x23, 0x0102, {}, "First"));
    rig.feed(build.packet(1, 1, build.text("one")));
    rig.feed(build.packet(1, 2, build.text("two")));
    CHECK(rig.sink.pages.empty());
    rig.feed(build.header(1, 0x24));

    REQUIRE(rig.sink.pages.size() == 1);
    const auto& page = rig.sink.pages[0];
    CHECK(page.header().magazine == 1);
    CHECK(page.header().page == 0x23);
    CHECK(page.header().subcode == 0x0102);
    CHECK(page.at(0, 8).character == U'F');
    CHECK(page.at(1, 0).character == U'o');
    CHECK(page.at(2, 2).character == U'o');
    CHECK(rig.assembly.headers == 2);
    CHECK(rig.assembly.pages == 1);
    rig.assembler.flush();
    CHECK(rig.sink.pages.size() == 2);
    CHECK(rig.sink.pages[1].header().page == 0x24);
}

TEST_CASE("The sub-code is read from its four digits", "[teletext][assembler]")
{
    const auto subcode = GENERATE(std::uint16_t{0x0000}, std::uint16_t{0x3F7F}, std::uint16_t{0x0001}, std::uint16_t{0x0070},
        std::uint16_t{0x0F00}, std::uint16_t{0x3000}, std::uint16_t{0x2A5C}, std::uint16_t{0x1234});
    Rig rig;

    rig.feed(build.header(1, 0x00, subcode));
    rig.assembler.flush();

    REQUIRE(rig.sink.pages.size() == 1);
    CHECK(rig.sink.pages[0].header().subcode == subcode);
}

TEST_CASE("The page number is read from its two digits", "[teletext][assembler]")
{
    const auto page = GENERATE(std::uint8_t{0x00}, std::uint8_t{0x01}, std::uint8_t{0x10}, std::uint8_t{0x99}, std::uint8_t{0xA5}, std::uint8_t{0xFE});
    Rig rig;

    rig.feed(build.header(5, page));
    rig.assembler.flush();

    REQUIRE(rig.sink.pages.size() == 1);
    CHECK(rig.sink.pages[0].header().page == page);
    CHECK(rig.sink.pages[0].header().magazine == 5);
}

TEST_CASE("Each control bit of the header is read from its place", "[teletext][assembler]")
{
    const auto flag = GENERATE(Catch::Generators::range(0, 8));
    Controls controls;
    bool* const named[] = {&controls.erase, &controls.newsflash, &controls.subtitle, &controls.suppress_header, &controls.update,
        &controls.interrupted, &controls.inhibit_display, &controls.serial};
    *named[flag] = true;
    Rig rig;

    rig.feed(build.header(1, 0x10, 0, controls));
    rig.assembler.flush();

    REQUIRE(rig.sink.pages.size() == 1);
    const auto& header = rig.sink.pages[0].header();
    const bool read[] = {header.erase, header.newsflash, header.subtitle, header.suppress_header, header.update, header.interrupted,
        header.inhibit_display, header.serial};
    for (int each = 0; each < 8; ++each) { CHECK(read[each] == (each == flag)); }
    CHECK(header.national_option == 0);
}

TEST_CASE("The three national option bits are read as one number with C12 first", "[teletext][assembler]")
{
    const auto option = GENERATE(Catch::Generators::range(0, 8));
    Controls controls;
    controls.national_option = static_cast<unsigned>(option);
    Rig rig;

    rig.feed(build.header(1, 0x10, 0, controls));
    rig.assembler.flush();

    REQUIRE(rig.sink.pages.size() == 1);
    CHECK(rig.sink.pages[0].header().national_option == option);
    CHECK_FALSE(rig.sink.pages[0].header().serial);
}

TEST_CASE("In parallel mode a header ends only the page of its own magazine", "[teletext][assembler]")
{
    Rig rig;
    rig.feed(build.header(1, 0x10));
    rig.feed(build.header(2, 0x20));
    rig.feed(build.packet(1, 1, build.text("A")));
    rig.feed(build.packet(2, 1, build.text("B")));
    rig.feed(build.header(2, 0x21));

    REQUIRE(rig.sink.pages.size() == 1);
    CHECK(rig.sink.pages[0].header().page == 0x20);
    CHECK(rig.sink.pages[0].at(1, 0).character == U'B');
    rig.assembler.flush();
    REQUIRE(rig.sink.pages.size() == 3);
    CHECK(rig.sink.pages[1].header().page == 0x10);
    CHECK(rig.sink.pages[1].at(1, 0).character == U'A');
    CHECK(rig.sink.pages[2].header().page == 0x21);
}

TEST_CASE("In serial mode a header ends the page of any magazine", "[teletext][assembler]")
{
    Controls serial;
    serial.serial = true;
    Rig rig;
    rig.feed(build.header(1, 0x10, 0, serial));
    rig.feed(build.packet(1, 1, build.text("A")));
    rig.feed(build.header(2, 0x20, 0, serial));

    REQUIRE(rig.sink.pages.size() == 1);
    CHECK(rig.sink.pages[0].header().page == 0x10);
    CHECK(rig.sink.pages[0].at(1, 0).character == U'A');
}

TEST_CASE("A filler header ends a page and starts none, so the rows after it have no page", "[teletext][assembler]")
{
    Rig rig;
    rig.feed(build.header(1, 0x10));
    rig.feed(build.packet(1, 1, build.text("A")));
    rig.feed(build.header(1, 0xFF));
    rig.feed(build.packet(1, 1, build.text("B")));
    rig.assembler.flush();

    REQUIRE(rig.sink.pages.size() == 1);
    CHECK(rig.sink.pages[0].header().page == 0x10);
    CHECK(rig.assembly.filler_headers == 1);
    CHECK(rig.assembly.orphan_packets == 1);
}

TEST_CASE("Packets with no page in progress in their magazine are counted", "[teletext][assembler]")
{
    Rig rig;
    rig.feed(build.packet(3, 1, build.text("A")));
    rig.feed(build.packet(3, 26, build.enhancement_data(0, {build.triplet(63, 0x1F, 0)})));
    rig.feed(build.packet(3, 28, build.designation_data(0, 0, 0, 8)));
    rig.feed(build.header(4, 0x10));
    rig.feed(build.packet(3, 2, build.text("B")));
    rig.assembler.flush();

    CHECK(rig.assembly.orphan_packets == 4);
    CHECK(rig.assembly.pages == 1);
}

TEST_CASE("A header with two wrong bits ends the page in progress and the rows after it join no page", "[teletext][assembler]")
{
    Rig rig;
    rig.feed(build.header(1, 0x10));
    rig.feed(build.packet(1, 1, build.text("kept")));
    auto damaged = build.header(1, 0x11);
    damaged.data[0] ^= 0x03;
    rig.feed(damaged);
    rig.feed(build.packet(1, 1, build.text("lost")));
    rig.feed(build.packet(1, 2, build.text("lost")));
    rig.assembler.flush();

    REQUIRE(rig.sink.pages.size() == 1);
    CHECK(rig.sink.pages[0].header().page == 0x10);
    CHECK(rig.sink.pages[0].at(1, 0).character == U'k');
    CHECK(rig.sink.pages[0].at(1, 1).character == U'e');
    CHECK(rig.sink.pages[0].at(2, 0).character == U' ');
    CHECK(rig.assembly.unreadable_headers == 1);
    CHECK(rig.assembly.orphan_packets == 2);
    CHECK(rig.assembly.headers == 1);
}

TEST_CASE("A damaged header of one magazine leaves the page of another alone", "[teletext][assembler]")
{
    Rig rig;
    rig.feed(build.header(1, 0x10));
    rig.feed(build.header(2, 0x20));
    auto damaged = build.header(1, 0x11);
    damaged.data[0] ^= 0x03;
    rig.feed(damaged);
    rig.feed(build.packet(2, 1, build.text("two")));
    rig.assembler.flush();

    REQUIRE(rig.sink.pages.size() == 2);
    CHECK(rig.sink.pages[0].header().magazine == 1);
    CHECK(rig.sink.pages[1].header().magazine == 2);
    CHECK(rig.sink.pages[1].at(1, 0).character == U't');
}

TEST_CASE("A header with one wrong bit in any of its eight bytes is mended", "[teletext][assembler]")
{
    const auto byte = GENERATE(Catch::Generators::range(0, 8));
    Rig rig;
    auto header = build.header(1, 0x37, 0x1234 & 0x3F7F);
    header.data[static_cast<std::size_t>(byte)] ^= 0x10;

    rig.feed(header);
    rig.assembler.flush();

    REQUIRE(rig.sink.pages.size() == 1);
    CHECK(rig.sink.pages[0].header().page == 0x37);
    CHECK(rig.sink.pages[0].header().subcode == (0x1234 & 0x3F7F));
    CHECK(rig.assembly.unreadable_headers == 0);
}

TEST_CASE("A later packet of the same row replaces the earlier one", "[teletext][assembler]")
{
    Rig rig;
    rig.feed(build.header(1, 0x10));
    rig.feed(build.packet(1, 5, build.text("old")));
    rig.feed(build.packet(1, 5, build.text("new")));
    rig.assembler.flush();

    REQUIRE(rig.sink.pages.size() == 1);
    CHECK(rig.sink.pages[0].at(5, 0).character == U'n');
}

TEST_CASE("Rows 25, 27, 30 and 31 and a magazine outside 1 to 8 are counted and left", "[teletext][assembler]")
{
    Rig rig;
    rig.feed(build.header(1, 0x10));
    for (const unsigned row : {25U, 27U, 30U, 31U}) { rig.feed(build.packet(1, row, build.text("x"))); }
    TeletextPacket outside = build.packet(1, 1, build.text("x"));
    outside.magazine = 0;
    rig.feed(outside);
    outside.magazine = 9;
    rig.feed(outside);
    rig.assembler.flush();

    CHECK(rig.assembly.ignored_packets == 6);
    CHECK(rig.sink.pages.size() == 1);
}

TEST_CASE("A packet X/26 reaches the page it comes with", "[teletext][assembler]")
{
    Rig rig;
    rig.feed(build.header(1, 0x10));
    rig.feed(build.packet(1, 26, build.enhancement_data(0, {build.triplet(41, 0x04, 0), build.triplet(2, 0x11, 'e'), build.triplet(63, 0x1F, 0)})));
    rig.assembler.flush();

    REQUIRE(rig.sink.pages.size() == 1);
    CHECK(rig.sink.pages[0].at(1, 2).character == U'e');
    CHECK(rig.sink.pages[0].at(1, 2).combining == 0x0300);
}

TEST_CASE("An enhancement packet whose designation code has two wrong bits is counted", "[teletext][assembler]")
{
    Rig rig;
    rig.feed(build.header(1, 0x10));
    auto data = build.enhancement_data(0, {build.triplet(63, 0x1F, 0)});
    data[0] ^= 0x03;
    rig.feed(build.packet(1, 26, data));
    rig.feed(build.packet(1, 28, data));
    rig.feed(build.packet(1, 29, data));
    rig.assembler.flush();

    CHECK(rig.assembly.unreadable_enhancements == 3);
}

TEST_CASE("The default sets come from the most specific designation received", "[teletext][assembler]")
{
    struct Case {
        bool m29_4;
        bool m29_0;
        bool x28_4;
        bool x28_0;
        char32_t expected;
    };
    // Header German, M/29/4 Italian, M/29/0 French, X/28/4 Czech, X/28/0 Polish.
    const auto each = GENERATE(Case{false, false, false, false, 0x00E4}, Case{true, false, false, false, 0x00E0}, Case{true, true, false, false, 0x00E2},
        Case{true, true, true, false, 0x00E1}, Case{true, true, true, true, 0x017C}, Case{false, false, true, false, 0x00E1},
        Case{false, true, false, true, 0x017C});
    INFO(each.m29_4 << each.m29_0 << each.x28_4 << each.x28_0);
    Controls german;
    german.national_option = 1;
    Rig rig;
    if (each.m29_4) { rig.feed(build.packet(1, 29, build.designation_data(4, 0, 0, 3))); }
    if (each.m29_0) { rig.feed(build.packet(1, 29, build.designation_data(0, 0, 0, 4))); }
    rig.feed(build.header(1, 0x10, 0, german));
    rig.feed(build.packet(1, 1, build.text(std::vector<std::uint8_t>{brace})));
    if (each.x28_4) { rig.feed(build.packet(1, 28, build.designation_data(4, 0, 0, 6))); }
    if (each.x28_0) { rig.feed(build.packet(1, 28, build.designation_data(0, 0, 0, 8))); }
    rig.assembler.flush();

    REQUIRE(rig.sink.pages.size() == 1);
    CHECK(rig.sink.pages[0].at(1, 0).character == each.expected);
}

TEST_CASE("A designation of a magazine applies to each of its pages and not to another magazine", "[teletext][assembler]")
{
    Rig rig;
    rig.feed(build.packet(1, 29, build.designation_data(0, 0, 0, 4)));
    rig.feed(build.header(1, 0x10));
    rig.feed(build.packet(1, 1, build.text(std::vector<std::uint8_t>{brace})));
    rig.feed(build.header(1, 0x11));
    rig.feed(build.packet(1, 1, build.text(std::vector<std::uint8_t>{brace})));
    rig.feed(build.header(2, 0x20));
    rig.feed(build.packet(2, 1, build.text(std::vector<std::uint8_t>{brace})));
    rig.assembler.flush();

    REQUIRE(rig.sink.pages.size() == 3);
    CHECK(rig.sink.pages[0].at(1, 0).character == 0x00E2);
    CHECK(rig.sink.pages[1].at(1, 0).character == 0x00E2);
    CHECK(rig.sink.pages[2].at(1, 0).character == 0x00BC);
}

TEST_CASE("A page that states a function other than basic text is not handed on", "[teletext][assembler]")
{
    struct Case {
        unsigned function;
        unsigned coding;
    };
    const auto each = GENERATE(Case{3, 0}, Case{1, 0}, Case{12, 0}, Case{0, 1}, Case{0, 7}, Case{2, 2});
    Rig rig;
    rig.feed(build.header(1, 0x10));
    rig.feed(build.packet(1, 28, build.designation_data(0, each.function, each.coding, 0)));
    rig.assembler.flush();

    CHECK(rig.sink.pages.empty());
    CHECK(rig.assembly.non_text_pages == 1);
    CHECK(rig.assembly.pages == 0);
}

TEST_CASE("A packet X/28 of another designation code, or M/29 with another function, is counted and left", "[teletext][assembler]")
{
    Rig rig;
    rig.feed(build.header(1, 0x10));
    rig.feed(build.packet(1, 28, build.designation_data(1, 0, 0, 8)));
    rig.feed(build.packet(1, 28, build.designation_data(3, 0, 0, 8)));
    rig.feed(build.packet(1, 29, build.designation_data(1, 0, 0, 8)));
    rig.feed(build.packet(1, 29, build.designation_data(0, 1, 0, 8)));
    rig.assembler.flush();

    CHECK(rig.assembly.ignored_packets == 4);
    CHECK(rig.sink.pages.size() == 1);
}

TEST_CASE("A designation packet whose first triplet has two wrong bits is counted", "[teletext][assembler]")
{
    Rig rig;
    rig.feed(build.header(1, 0x10));
    auto data = build.designation_data(0, 0, 0, 8);
    data[1] ^= 0x03;
    rig.feed(build.packet(1, 28, data));
    rig.feed(build.packet(1, 29, data));
    rig.assembler.flush();

    CHECK(rig.assembly.unreadable_enhancements == 2);
    CHECK(rig.sink.pages.size() == 1);
}

TEST_CASE("A page with a header and no row is still handed on, with its erase flag", "[teletext][assembler]")
{
    Controls erase;
    erase.erase = true;
    Rig rig;
    rig.feed(build.header(1, 0x10, 0, erase));
    rig.assembler.flush();
    rig.assembler.flush();

    REQUIRE(rig.sink.pages.size() == 1);
    CHECK(rig.sink.pages[0].header().erase);
    CHECK(rig.sink.pages[0].at(5, 5) == TeletextCell{});
}

TEST_CASE("A flush with nothing in progress hands on nothing", "[teletext][assembler]")
{
    Rig rig;

    rig.assembler.flush();

    CHECK(rig.sink.pages.empty());
    CHECK(rig.assembly.pages == 0);
}

TEST_CASE("The pages of every magazine are kept apart, magazine 8 included", "[teletext][assembler]")
{
    Rig rig;
    for (unsigned magazine = 1; magazine <= 8; ++magazine) {
        rig.feed(build.header(magazine, static_cast<std::uint8_t>(magazine * 0x11)));
        rig.feed(build.packet(magazine, 1, build.text(std::vector<std::uint8_t>{static_cast<std::uint8_t>('0' + magazine)})));
    }
    rig.assembler.flush();

    REQUIRE(rig.sink.pages.size() == 8);
    for (unsigned magazine = 1; magazine <= 8; ++magazine) {
        const auto& page = rig.sink.pages[magazine - 1];
        CHECK(page.header().magazine == magazine);
        CHECK(page.header().page == magazine * 0x11);
        CHECK(page.at(1, 0).character == static_cast<char32_t>('0' + magazine));
    }
}

TEST_CASE("The rendering counts of a page reach the caller", "[teletext][assembler]")
{
    Rig rig;
    rig.feed(build.header(1, 0x10, 0, {}, "x"));
    auto row = build.text("A");
    row[0] = 0x41;
    rig.feed(build.packet(1, 1, row));
    rig.assembler.flush();

    CHECK(rig.rendering.parity_errors == 1);
}

TEST_CASE("The time stamp of the header packet is the time stamp of the page", "[teletext][assembler][pts]")
{
    Rig rig;
    auto stamped = build.header(1, 0x10);
    stamped.pts = 123'456;
    rig.feed(stamped);
    auto row = build.packet(1, 1, build.text("a"));
    row.pts = 999;
    rig.feed(row);
    rig.feed(build.header(1, 0x11));
    rig.assembler.flush();

    REQUIRE(rig.sink.pages.size() == 2);
    const auto first = rig.sink.pages[0].pts();
    CHECK(testing::present(first) == 123'456);
    CHECK_FALSE(rig.sink.pages[1].pts().has_value());
}

TEST_CASE("The assembler writes the pages it completes and drops at Debug and the packets it leaves out at Trace", "[teletext][assembler][diagnostics]")
{
    using application::DiagnosticLevel;
    Rig rig;
    rig.feed(build.packet(1, 5, build.text("orphan")));
    rig.feed(build.packet(2, 27, build.text("left out")));
    rig.feed(build.header(1, 0x10));
    rig.feed(build.header(1, 0x11));
    rig.assembler.flush();

    CHECK(rig.diagnostics.count(DiagnosticLevel::trace, "teletext.assembler") == 2);
    CHECK(rig.diagnostics.count(DiagnosticLevel::debug, "teletext.assembler") == 2);
    CHECK(rig.diagnostics.last_message("teletext.assembler").find("was completed") != std::string::npos);
    CHECK(rig.diagnostics.count(DiagnosticLevel::warning) == 0);
}

TEST_CASE("A header that cannot be read is written at Debug before the page it ends", "[teletext][assembler][diagnostics]")
{
    using application::DiagnosticLevel;
    Rig rig;
    rig.feed(build.header(1, 0x10));
    auto damaged = build.header(1, 0x11);
    damaged.data[0] ^= 0x03;
    rig.feed(damaged);

    CHECK(rig.diagnostics.count(DiagnosticLevel::debug, "teletext.assembler") == 2);
    CHECK(rig.diagnostics.lines()[0].message.find("could not be read") != std::string::npos);
}

TEST_CASE("The assembler writes nothing when the level it would write at is not taken", "[teletext][assembler][diagnostics]")
{
    Rig rig;
    rig.diagnostics.take_from(application::DiagnosticLevel::warning);

    rig.feed(build.packet(1, 5, build.text("orphan")));
    rig.feed(build.header(1, 0x10));
    rig.assembler.flush();

    CHECK(rig.diagnostics.lines().empty());
    CHECK(rig.assembly.orphan_packets == 1);
    CHECK(rig.assembly.pages == 1);
}