#include <chrono>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "application/guide_assembler.hpp"

using namespace qvn::application;
using namespace std::chrono_literals;
using Catch::Matchers::ContainsSubstring;
using qvn::domain::ServiceId;

namespace {

std::chrono::sys_seconds at(int year, unsigned month, unsigned day, int hour, int minute)
{
    return std::chrono::sys_seconds(std::chrono::sys_days(std::chrono::year(year) / std::chrono::month(month) / std::chrono::day(day))) + std::chrono::hours(hour) + std::chrono::minutes(minute);
}

GuideEvent event(std::uint16_t service, std::uint16_t id, std::chrono::sys_seconds starts, std::chrono::seconds lasts, std::string title,
    std::string description = "")
{
    return GuideEvent{8572, 203, ServiceId(service), id, starts, lasts, std::move(title), std::move(description)};
}

std::size_t count(const std::string& text, std::string_view piece)
{
    std::size_t found = 0;
    for (auto at = text.find(piece); at != std::string::npos; at = text.find(piece, at + piece.size())) {
        ++found;
    }
    return found;
}

} // namespace

TEST_CASE("A guide names each channel once and orders its programmes by start", "[application][guide]")
{
    const std::vector events{event(1552, 2, at(2026, 12, 7, 15, 0), 30min, "Later"), event(1551, 1, at(2026, 12, 7, 14, 0), 60min, "First"),
        event(1552, 1, at(2026, 12, 7, 14, 0), 60min, "Earlier")};

    const auto guide = GuideAssembler().assemble(events).value();

    CHECK(count(guide, "<channel id=\"8572.203.1551\"/>") == 1);
    CHECK(count(guide, "<channel id=\"8572.203.1552\"/>") == 1);
    CHECK(guide.find("Earlier") < guide.find("Later"));
    CHECK_THAT(guide, ContainsSubstring("start=\"20261207140000 +0000\" stop=\"20261207150000 +0000\" channel=\"8572.203.1551\""));
}

TEST_CASE("Italian accents pass whole and markup in a title is escaped", "[application][guide]")
{
    const std::vector events{event(1551, 1, at(2026, 12, 7, 12, 55), 25min, "Caff\xC3\xA8 Italia <live> & \"pi\xC3\xB9\"", "Perch\xC3\xA9 s\xC3\xAC")};

    const auto guide = GuideAssembler().assemble(events).value();

    CHECK_THAT(guide, ContainsSubstring("<title>Caff\xC3\xA8 Italia &lt;live&gt; &amp; &quot;pi\xC3\xB9&quot;</title>"));
    CHECK_THAT(guide, ContainsSubstring("<desc>Perch\xC3\xA9 s\xC3\xAC</desc>"));
}

TEST_CASE("Bytes that are not UTF-8 become U+FFFD and never break the document", "[application][guide]")
{
    const std::string broken = std::string("Caff\xE8 ") + "\xC3" + " \xED\xA0\x80 \xC0\xAF \xF4\x90\x80\x80 end\xE2\x82";
    const std::vector events{event(1551, 1, at(2026, 12, 7, 12, 0), 10min, broken)};

    const auto guide = GuideAssembler().assemble(events).value();

    CHECK_THAT(guide, ContainsSubstring("<title>Caff\xEF\xBF\xBD "));
    CHECK_THAT(guide, ContainsSubstring(" end\xEF\xBF\xBD\xEF\xBF\xBD</title>"));
    CHECK(guide.find('\xE8') == std::string::npos);
    CHECK(guide.find("\xED\xA0\x80") == std::string::npos);
    CHECK_THAT(guide, ContainsSubstring("</tv>"));
}

TEST_CASE("Control characters are dropped, line breaks are kept", "[application][guide]")
{
    const std::vector events{event(1551, 1, at(2026, 12, 7, 12, 0), 10min, std::string("A\x01\x1F") + "B", std::string("one\ntwo\0three", 13))};

    const auto guide = GuideAssembler().assemble(events).value();

    CHECK_THAT(guide, ContainsSubstring("<title>AB</title>"));
    CHECK_THAT(guide, ContainsSubstring("<desc>one\ntwothree</desc>"));
}

TEST_CASE("XMLTV omits forbidden Unicode scalars and retains adjacent legal characters", "[application][guide][boundary]")
{
    const std::string text = "A\xEF\xBF\xBD\xEF\xBF\xBE\xEF\xBF\xBF\xF0\x9F\x8E\xAC" "B";
    const std::string expected = "A\xEF\xBF\xBD\xF0\x9F\x8E\xAC" "B";
    const std::vector events{event(1551, 1, at(2026, 12, 7, 12, 0), 10min, text, text)};
    const std::vector channels{GuideChannel{8572, 203, ServiceId(1551), 1, text}};

    const auto by_service = GuideAssembler().assemble(events);
    const auto by_channel = GuideAssembler().assemble(events, channels);
    REQUIRE(by_service);
    REQUIRE(by_channel);
    for (const auto* guide : {&*by_service, &*by_channel}) {
        CHECK_THAT(*guide, ContainsSubstring("<title>" + expected + "</title>"));
        CHECK_THAT(*guide, ContainsSubstring("<desc>" + expected + "</desc>"));
    }
    CHECK_THAT(*by_channel, ContainsSubstring("<display-name>" + expected + "</display-name>"));
}

TEST_CASE("An event announced again is written once, as last announced", "[application][guide]")
{
    const std::vector events{event(1551, 7, at(2026, 12, 7, 20, 0), 60min, "Old title"), event(1551, 7, at(2026, 12, 7, 20, 30), 90min, "New title")};

    const auto guide = GuideAssembler().assemble(events).value();

    CHECK(count(guide, "<programme ") == 1);
    CHECK_THAT(guide, ContainsSubstring("New title"));
    CHECK_THAT(guide, ContainsSubstring("start=\"20261207203000 +0000\" stop=\"20261207220000 +0000\""));
    CHECK(guide.find("Old title") == std::string::npos);
}

TEST_CASE("A programme across midnight and across a year keeps universal time", "[application][guide]")
{
    const std::vector events{event(1551, 1, at(2026, 12, 31, 23, 30), 60min, "Countdown")};

    const auto guide = GuideAssembler().assemble(events).value();

    CHECK_THAT(guide, ContainsSubstring("start=\"20261231233000 +0000\" stop=\"20270101003000 +0000\""));
}

TEST_CASE("An event of no length or of negative length is left out", "[application][guide]")
{
    const std::vector events{event(1551, 1, at(2026, 12, 7, 12, 0), 0s, "Nothing"), event(1551, 2, at(2026, 12, 7, 12, 0), -5min, "Backwards"),
        event(1551, 3, at(2026, 12, 7, 12, 0), 1s, "Shortest")};

    const auto guide = GuideAssembler().assemble(events).value();

    CHECK(count(guide, "<programme ") == 1);
    CHECK_THAT(guide, ContainsSubstring("Shortest"));
}

TEST_CASE("No event gives an empty, well-formed guide", "[application][guide]")
{
    const auto guide = GuideAssembler().assemble({}).value();

    CHECK(guide == "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<tv generator-info-name=\"qvntuner\">\n</tv>\n");
}

TEST_CASE("An overflowing event refuses either guide shape with a named reason", "[application][guide][boundary]")
{
    const std::vector events{
        event(1551, 1, std::chrono::sys_seconds::max() - 1s, 2s, "Overflow"),
        event(1551, 2, at(2026, 12, 7, 12, 0), 1s, "Valid"),
        event(1551, 3, at(2026, 12, 7, 12, 0), std::chrono::seconds::max(), "Maximum duration"),
    };
    const std::vector channels{GuideChannel{8572, 203, ServiceId(1551), 1, "One"}};
    for (const auto& guide : {GuideAssembler().assemble(events), GuideAssembler().assemble(events, channels)}) {
        REQUIRE_FALSE(guide);
        CHECK(guide.error() == GuideAssemblyError::time_overflow);
    }
}

TEST_CASE("XMLTV timestamps accept the four-digit calendar edges, not neighbouring seconds", "[application][guide][boundary]")
{
    const auto first = at(1, 1, 1, 0, 0);
    const auto last = at(9999, 12, 31, 23, 59) + 59s;
    const std::vector channels{GuideChannel{8572, 203, ServiceId(1551), 1, "One"}};
    const std::vector valid{event(1551, 1, first, 1s, "First"), event(1551, 2, last - 1s, 1s, "Last")};
    for (const auto& guide : {GuideAssembler().assemble(valid), GuideAssembler().assemble(valid, channels)}) {
        REQUIRE(guide);
        CHECK_THAT(*guide, ContainsSubstring("start=\"00010101000000 +0000\" stop=\"00010101000001 +0000\""));
        CHECK_THAT(*guide, ContainsSubstring("start=\"99991231235958 +0000\" stop=\"99991231235959 +0000\""));
    }
    for (const auto& invalid : {event(1551, 3, first - 1s, 1s, "Before"), event(1551, 4, last, 1s, "After"),
        event(1551, 5, last + 1s, 1s, "Too late"), event(1551, 6, std::chrono::sys_seconds::min(), 1s, "Minimum"),
        event(1551, 7, std::chrono::sys_seconds::max() - 1s, 1s, "Maximum")}) {
        const std::vector events{invalid};
        for (const auto& guide : {GuideAssembler().assemble(events), GuideAssembler().assemble(events, channels)}) {
            REQUIRE_FALSE(guide);
            CHECK(guide.error() == GuideAssemblyError::time_overflow);
        }
    }
}

TEST_CASE("The short and the long description of an event are written as one text", "[application][guide][details]")
{
    const auto desc = [](std::string brief, std::string extended) {
        auto described = event(1551, 1, at(2026, 12, 7, 12, 0), 10min, "T", std::move(brief));
        described.details.extended_description = std::move(extended);
        const auto guide = GuideAssembler().assemble(std::vector{described}).value();
        const auto opened = guide.find("<desc>");
        if (opened == std::string::npos) { return std::string(); }
        const auto from = opened + 6;
        return guide.substr(from, guide.find("</desc>") - from);
    };
    const std::string lead = "Il documentario racconta il viaggio di una famiglia siciliana lungo ";
    REQUIRE(lead.size() >= 64);
    const auto joined = [&](std::string end, std::string extended) { return desc(lead + std::move(end), std::move(extended)); };

    SECTION("one description adds nothing") {
        CHECK(desc("", "") == "");
        CHECK(desc("Solo breve", "") == "Solo breve");
        CHECK(desc("", "Solo <lungo> & completo") == "Solo &lt;lungo&gt; &amp; completo");
        CHECK(desc("Una storia", "Una storia di mare") == "Una storia di mare");
        CHECK(desc("Uguale", "Uguale") == "Uguale");
    }
    SECTION("a word cut by a full descriptor is whole again") {
        CHECK(joined("la cul", "tura italiana") == lead + "la cultura italiana");
        CHECK(joined("la citt", "\xC3\xA0 di notte") == lead + "la citt\xC3\xA0 di notte");
        CHECK(joined("il Fu", "\xC3\x9F" "ball") == lead + "il Fu\xC3\x9F" "ball");
        CHECK(joined("le pagine dell'", "Arma") == lead + "le pagine dell'Arma");
        CHECK(joined("le pagine dell\xE2\x80\x99", "Arma") == lead + "le pagine dell\xE2\x80\x99" "Arma");
        CHECK(joined("gli anni dal 19", "98 a oggi") == lead + "gli anni dal 1998 a oggi");
    }
    SECTION("a cut beside a space or before punctuation stays on its line") {
        CHECK(joined("la costa", " orientale") == lead + "la costa orientale");
        CHECK(desc("Commedia ", "di Mario Monicelli") == "Commedia di Mario Monicelli");
        CHECK(joined("la costa", ", poi il mare") == lead + "la costa, poi il mare");
        CHECK(desc("Regia di Rosi", "; replica") == "Regia di Rosi; replica");
    }
    SECTION("two texts of their own are never glued") {
        CHECK(desc("Commedia", "di Mario Monicelli") == "Commedia\ndi Mario Monicelli");
        CHECK(desc("Film del 2024", "90 minuti") == "Film del 2024\n90 minuti");
        CHECK(desc("Replica de 'Il film'", "Regia di Rosi") == "Replica de 'Il film'\nRegia di Rosi");
        CHECK(joined("la costa.", "con Mario Rossi") == lead + "la costa.\ncon Mario Rossi");
        CHECK(joined("la costa!", "con Mario Rossi") == lead + "la costa!\ncon Mario Rossi");
        CHECK(joined("la costa?", "con Mario Rossi") == lead + "la costa?\ncon Mario Rossi");
        CHECK(joined("la costa\xE2\x80\xA6", "con Mario Rossi") == lead + "la costa\xE2\x80\xA6\ncon Mario Rossi");
        CHECK(joined("la costa\n", "con Mario Rossi") == lead + "la costa\n\ncon Mario Rossi");
        CHECK(joined("la costa", "Regia di Rosi") == lead + "la costa\nRegia di Rosi");
        CHECK(desc("Il riassunto.", "\xC3\x88 il testo") == "Il riassunto.\n\xC3\x88 il testo");
        CHECK(desc("Replica", "\"Il film\"") == "Replica\n&quot;Il film&quot;");
    }
    SECTION("the length that makes a cut is exact") {
        const std::string below(63, 'x');
        const std::string at_bound(64, 'x');
        CHECK(desc(below, "yz") == below + "\nyz");
        CHECK(desc(at_bound, "yz") == at_bound + "yz");
    }
    SECTION("the edges of the small letters of Latin-1") {
        CHECK(joined("x", "\xC3\x9E") == lead + "x\n\xC3\x9E");
        CHECK(joined("x", "\xC3\xB7") == lead + "x\n\xC3\xB7");
        CHECK(joined("x", "\xC3\xBF") == lead + "x\xC3\xBF");
        CHECK(joined("x", "\xC4\x80") == lead + "x\n\xC4\x80");
    }
}

TEST_CASE("Each main genre of an event is one category, once, and the others are left out", "[application][guide][details]")
{
    auto genred = event(1551, 1, at(2026, 12, 7, 12, 0), 10min, "T");
    genred.details.content = {{1, 3, 0}, {1, 5, 0}, {4, 1, 0}, {10, 0, 0}, {0, 0, 0}, {11, 2, 0}, {15, 1, 7}};

    const auto guide = GuideAssembler().assemble(std::vector{genred}).value();

    CHECK(count(guide, "<category>") == 3);
    CHECK_THAT(guide, ContainsSubstring("<category>Movie/Drama</category>"));
    CHECK_THAT(guide, ContainsSubstring("<category>Sports</category>"));
    CHECK_THAT(guide, ContainsSubstring("<category>Leisure hobbies</category>"));
    CHECK(guide.find("Movie/Drama") < guide.find("Sports"));
    CHECK(guide.find("Sports") < guide.find("Leisure hobbies"));
}

TEST_CASE("A rating from 1 to 15 is an age three above it and is named by its country", "[application][guide][details]")
{
    auto rated = event(1551, 1, at(2026, 12, 7, 12, 0), 10min, "T");
    rated.details.ratings = {{"ITA", 11}, {"DEU", 1}, {"FRA", 0}, {"GBR", 16}, {"USA", 15}};

    const auto guide = GuideAssembler().assemble(std::vector{rated}).value();

    CHECK_THAT(guide, ContainsSubstring("<rating system=\"DVB-ITA\">\n      <value>14+</value>\n    </rating>"));
    CHECK_THAT(guide, ContainsSubstring("<rating system=\"DVB-DEU\">\n      <value>4+</value>"));
    CHECK_THAT(guide, ContainsSubstring("<rating system=\"DVB-USA\">\n      <value>18+</value>"));
    CHECK(count(guide, "<rating ") == 3);
}

TEST_CASE("A programme writes its description, categories and ratings in the order the format asks", "[application][guide][details]")
{
    auto full = event(1551, 1, at(2026, 12, 7, 12, 0), 10min, "T", "D");
    full.details.content = {{2, 0, 0}};
    full.details.ratings = {{"ITA", 5}};

    const auto guide = GuideAssembler().assemble(std::vector{full}).value();

    CHECK(guide.find("<title>") < guide.find("<desc>"));
    CHECK(guide.find("<desc>") < guide.find("<category>"));
    CHECK(guide.find("<category>") < guide.find("<rating "));
}

TEST_CASE("An event with no details is written as before", "[application][guide][details]")
{
    const auto guide = GuideAssembler().assemble(std::vector{event(1551, 1, at(2026, 12, 7, 12, 0), 10min, "T", "D")}).value();

    CHECK(count(guide, "<category>") == 0);
    CHECK(count(guide, "<rating ") == 0);
    CHECK_THAT(guide, ContainsSubstring("<title>T</title>\n    <desc>D</desc>\n  </programme>"));
}

TEST_CASE("A guide of channels alone lists each service once and equals the guide of no events", "[application][guide]")
{
    const std::vector<GuideChannel> channels{{8572, 203, ServiceId(1551), 1, "Uno <HD>"}, {8572, 203, ServiceId(1552), 2, "Due"},
        {8572, 203, ServiceId(1551), 9, "Uno again"}};

    const auto document = GuideAssembler().channels_only(channels);

    CHECK(document == GuideAssembler().assemble({}, channels).value());
    CHECK(count(document, "<channel id=") == 2);
    CHECK_THAT(document, ContainsSubstring("<channel id=\"1\">\n    <display-name>Uno &lt;HD&gt;</display-name>"));
    CHECK_FALSE(document.contains("Uno again"));
    CHECK(count(document, "<programme") == 0);
    CHECK(document.ends_with("</tv>\n"));
    CHECK(GuideAssembler().channels_only({}).ends_with("<tv generator-info-name=\"qvntuner\">\n</tv>\n"));
}
