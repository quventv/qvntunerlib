#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "application/teletext/subtitle_extractor.hpp"
#include "application/teletext/utf8_writer.hpp"
#include "teletext_page_builder.hpp"
#include "teletext_subtitle_pages.hpp"

using namespace qvn;
using namespace qvn::application::teletext;
using qvn::testing::subtitle_page;

namespace {

/// @brief Keeps the cues an extractor hands over.
class Cues final : public TeletextCueSink {
public:
    /// @brief Keeps a cue.
    /// @param found The cue.
    void cue(const TeletextCue& found) override { cues.push_back(found); }

    /// @brief The cues, in order.
    std::vector<TeletextCue> cues;
};

/// @brief Holds an extractor of the page 0x88 of the magazine 8 with its sink and counts.
struct Rig {
    Rig() = default;
    Rig(const Rig&) = delete;
    Rig& operator=(const Rig&) = delete;

    /// @brief Takes the cues.
    Cues sink;
    /// @brief The counts of the extractor.
    TeletextCueStats stats;
    /// @brief The extractor under test.
    TeletextSubtitleExtractor extractor{8, 0x88, sink, stats};
};

} // namespace

TEST_CASE("A subtitle page shows its boxed lines until a page that clears them", "[teletext][subtitle]")
{
    Rig rig;

    rig.extractor.page(subtitle_page(90'000, {{20, "Hello"}, {21, "world"}}));
    CHECK(rig.sink.cues.empty());
    rig.extractor.page(subtitle_page(270'000, {}));

    REQUIRE(rig.sink.cues.size() == 1);
    CHECK(rig.sink.cues[0].start_pts == 90'000);
    CHECK(rig.sink.cues[0].duration_ticks == 180'000);
    CHECK(rig.sink.cues[0].lines == std::vector<std::string>{"Hello", "world"});
    CHECK(rig.stats.cues == 1);
    CHECK(rig.stats.clearing_pages == 1);
}

TEST_CASE("Text outside the box is not a subtitle and lines are trimmed and kept in order of rows", "[teletext][subtitle]")
{
    Rig rig;
    auto page = subtitle_page(0, {{22, "  second  "}, {18, "first  gap"}, {19, "     "}});
    page.at(22, 0).character = U'x';
    page.at(18, 30).character = U'y';

    rig.extractor.page(page);
    rig.extractor.flush();

    REQUIRE(rig.sink.cues.size() == 1);
    CHECK(rig.sink.cues[0].lines == std::vector<std::string>{"first  gap", "second"});
}

TEST_CASE("A page of another number or magazine is left alone", "[teletext][subtitle]")
{
    Rig rig;

    rig.extractor.page(subtitle_page(0, {{20, "a"}}, 8, 0x89));
    rig.extractor.page(subtitle_page(0, {{20, "a"}}, 7, 0x88));
    rig.extractor.flush();

    CHECK(rig.sink.cues.empty());
    CHECK(rig.stats.untimed_pages == 0);
    CHECK(rig.stats.clearing_pages == 0);
}

TEST_CASE("A page with no time stamp is counted and leaves the subtitle shown alone", "[teletext][subtitle]")
{
    Rig rig;
    rig.extractor.page(subtitle_page(0, {{20, "kept"}}));

    rig.extractor.page(subtitle_page(std::nullopt, {{20, "lost"}}));
    rig.extractor.page(subtitle_page(90'000, {}));

    REQUIRE(rig.sink.cues.size() == 1);
    CHECK(rig.sink.cues[0].lines == std::vector<std::string>{"kept"});
    CHECK(rig.stats.untimed_pages == 1);
}

TEST_CASE("A page with the text already shown and no time stamp is untimed, not a repeat", "[teletext][subtitle]")
{
    Rig rig;
    rig.extractor.page(subtitle_page(0, {{20, "kept"}}));

    rig.extractor.page(subtitle_page(std::nullopt, {{20, "kept"}}));
    rig.extractor.page(subtitle_page(90'000, {}));

    REQUIRE(rig.sink.cues.size() == 1U);
    CHECK(rig.sink.cues[0].lines == std::vector<std::string>{"kept"});
    CHECK(rig.sink.cues[0].duration_ticks == 90'000U);
    CHECK(rig.stats.untimed_pages == 1U);
    CHECK(rig.stats.repeated_pages == 0U);
}

TEST_CASE("The next page ends the subtitle shown and starts its own, which the end of the stream cuts to the longest", "[teletext][subtitle]")
{
    Rig rig;

    rig.extractor.page(subtitle_page(0, {{20, "one"}}));
    rig.extractor.page(subtitle_page(180'000, {{20, "two"}}));
    rig.extractor.flush();

    REQUIRE(rig.sink.cues.size() == 2);
    CHECK(rig.sink.cues[0].duration_ticks == 180'000);
    CHECK(rig.sink.cues[1].start_pts == 180'000);
    CHECK(rig.sink.cues[1].duration_ticks == TeletextSubtitleExtractor::max_cue_ticks);
    CHECK(rig.stats.capped_cues == 1);
}

TEST_CASE("A subtitle no page ends within the longest time is cut to it", "[teletext][subtitle]")
{
    Rig rig;

    rig.extractor.page(subtitle_page(0, {{20, "long"}}));
    rig.extractor.page(subtitle_page(TeletextSubtitleExtractor::max_cue_ticks * 2, {}));

    REQUIRE(rig.sink.cues.size() == 1);
    CHECK(rig.sink.cues[0].duration_ticks == TeletextSubtitleExtractor::max_cue_ticks);
    CHECK(rig.stats.capped_cues == 1);
}

TEST_CASE("A page at the same instant as the one shown gives no cue of its own", "[teletext][subtitle]")
{
    Rig rig;

    rig.extractor.page(subtitle_page(90'000, {{20, "gone"}}));
    rig.extractor.page(subtitle_page(90'000, {{20, "shown"}}));
    rig.extractor.page(subtitle_page(180'000, {}));

    REQUIRE(rig.sink.cues.size() == 1);
    CHECK(rig.sink.cues[0].lines == std::vector<std::string>{"shown"});
    CHECK(rig.stats.instant_cues == 1);
}

TEST_CASE("The time stamp wraps at 33 bits without changing the duration", "[teletext][subtitle]")
{
    Rig rig;
    const std::uint64_t start = TeletextSubtitleExtractor::pts_range - 90'000;

    rig.extractor.page(subtitle_page(start, {{20, "wrap"}}));
    rig.extractor.page(subtitle_page(90'000, {}));

    REQUIRE(rig.sink.cues.size() == 1);
    CHECK(rig.sink.cues[0].start_pts == start);
    CHECK(rig.sink.cues[0].duration_ticks == 180'000);
}

TEST_CASE("Concealed text and mosaics are spaces, the lower half of a double height character adds nothing and a mark is kept", "[teletext][subtitle]")
{
    Rig rig;
    auto page = subtitle_page(0, {{20, "a....b"}});
    page.at(20, 6).concealed = true;
    page.at(20, 7).mosaic = true;
    page.at(20, 8).size = CellSize::double_height_lower;
    page.at(20, 9).combining = 0x0301;
    page.at(20, 9).character = U'e';
    page.at(20, 10).character = U'\u20AC';
    page.at(20, 10).boxed = true;

    rig.extractor.page(page);
    rig.extractor.flush();

    REQUIRE(rig.sink.cues.size() == 1);
    CHECK(rig.sink.cues[0].lines == std::vector<std::string>{std::string("a  ") + "e\xCC\x81" + "\xE2\x82\xAC"});
}

TEST_CASE("A flush with nothing shown does nothing", "[teletext][subtitle]")
{
    Rig rig;

    rig.extractor.flush();
    rig.extractor.page(subtitle_page(0, {{20, "x"}}));
    rig.extractor.flush();
    rig.extractor.flush();

    CHECK(rig.sink.cues.size() == 1);
}

TEST_CASE("Characters are written as UTF-8", "[teletext][utf8]")
{
    struct Case {
        char32_t character;
        std::string expected;
    };
    const auto each = GENERATE(Case{U'A', "A"}, Case{0x00, std::string(1, '\0')}, Case{0x7F, "\x7F"}, Case{0x80, "\xC2\x80"},
        Case{0x00E9, "\xC3\xA9"}, Case{0x07FF, "\xDF\xBF"}, Case{0x0800, "\xE0\xA0\x80"}, Case{0x20AC, "\xE2\x82\xAC"},
        Case{0xFFFF, "\xEF\xBF\xBF"}, Case{0x10000, "\xF0\x90\x80\x80"}, Case{0x1FB00, "\xF0\x9F\xAC\x80"}, Case{0x10FFFF, "\xF4\x8F\xBF\xBF"},
        Case{0xD800, "\xEF\xBF\xBD"}, Case{0xDFFF, "\xEF\xBF\xBD"}, Case{0x110000, "\xEF\xBF\xBD"}, Case{0xFFFFFFFF, "\xEF\xBF\xBD"});
    std::string text;

    Utf8Writer().append(text, each.character);

    CHECK(text == each.expected);
}

TEST_CASE("A retransmission of the same text keeps one cue until the page that clears it", "[teletext][subtitle]")
{
    Rig rig;

    rig.extractor.page(subtitle_page(90'000, {{20, "Hello"}}));
    rig.extractor.page(subtitle_page(180'000, {{20, "Hello"}}));
    rig.extractor.page(subtitle_page(270'000, {{20, "Hello"}}));
    rig.extractor.page(subtitle_page(450'000, {}));

    REQUIRE(rig.sink.cues.size() == 1);
    CHECK(rig.sink.cues[0].start_pts == 90'000);
    CHECK(rig.sink.cues[0].duration_ticks == 360'000);
    CHECK(rig.stats.repeated_pages == 2);
    CHECK(rig.stats.cues == 1);
}

TEST_CASE("A retransmission that asks for an erase, or changes the text, starts a new cue", "[teletext][subtitle]")
{
    Rig rig;

    rig.extractor.page(subtitle_page(90'000, {{20, "Hello"}}));
    rig.extractor.page(subtitle_page(180'000, {{20, "Hello"}}, 8, 0x88, true));
    rig.extractor.page(subtitle_page(270'000, {{20, "World"}}));
    rig.extractor.flush();

    REQUIRE(rig.sink.cues.size() == 3);
    CHECK(rig.sink.cues[0].duration_ticks == 90'000);
    CHECK(rig.sink.cues[1].duration_ticks == 90'000);
    CHECK(rig.sink.cues[2].lines == std::vector<std::string>{"World"});
    CHECK(rig.stats.repeated_pages == 0);
}

TEST_CASE("A retransmission after the longest cue is a new cue", "[teletext][subtitle]")
{
    Rig rig;
    const std::uint64_t cap = TeletextSubtitleExtractor::max_cue_ticks;

    rig.extractor.page(subtitle_page(90'000, {{20, "Hello"}}));
    rig.extractor.page(subtitle_page(90'000 + cap, {{20, "Hello"}}));
    rig.extractor.flush();

    REQUIRE(rig.sink.cues.size() == 2);
    CHECK(rig.sink.cues[0].duration_ticks == cap);
    CHECK(rig.stats.repeated_pages == 0);
}

TEST_CASE("A time stamp that goes back is a new subtitle and cuts the one shown to the longest cue, even for the same text", "[teletext][subtitle]")
{
    Rig rig;

    rig.extractor.page(subtitle_page(900'000, {{20, "Hello"}}));
    // One tick back reads as almost a whole turn.
    rig.extractor.page(subtitle_page(899'999, {{20, "Hello"}}));

    REQUIRE(rig.sink.cues.size() == 1);
    CHECK(rig.sink.cues[0].start_pts == 900'000);
    CHECK(rig.sink.cues[0].duration_ticks == TeletextSubtitleExtractor::max_cue_ticks);
    CHECK(rig.stats.capped_cues == 1);
    CHECK(rig.stats.repeated_pages == 0);

    rig.extractor.flush();
    REQUIRE(rig.sink.cues.size() == 2);
    CHECK(rig.sink.cues[1].start_pts == 899'999);
    CHECK(rig.sink.cues[1].lines == std::vector<std::string>{"Hello"});
}