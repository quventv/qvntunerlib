#include <chrono>
#include <optional>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "../support/recording_diagnostics.hpp"
#include "application/guide_assembler.hpp"

using namespace qvn::application;
using namespace std::chrono_literals;
using Catch::Matchers::ContainsSubstring;
using qvn::domain::ServiceId;

namespace {

/// @brief Makes an instant.
/// @param year The year.
/// @param month The month.
/// @param day The day.
/// @param hour The hour.
/// @param minute The minute.
/// @return The instant, in universal time.
std::chrono::sys_seconds at(int year, unsigned month, unsigned day, int hour, int minute)
{
    return std::chrono::sys_seconds(std::chrono::sys_days(std::chrono::year(year) / std::chrono::month(month) / std::chrono::day(day))) + std::chrono::hours(hour) + std::chrono::minutes(minute);
}

/// @brief Makes an event.
/// @param service The service identifier.
/// @param id The event identifier.
/// @param starts The start.
/// @param lasts The length.
/// @param title The title.
/// @param description The short description.
/// @return The event.
GuideEvent event(std::uint16_t service, std::uint16_t id, std::chrono::sys_seconds starts, std::chrono::seconds lasts, std::string title,
    std::string description = "")
{
    return GuideEvent{8572, 203, ServiceId(service), id, starts, lasts, std::move(title), std::move(description)};
}

/// @brief Counts the places a text holds a piece.
/// @param text The text.
/// @param piece The piece.
/// @return The count.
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

namespace {

/// @brief Writes a guide of one split event among others that only lend their words.
class SplitGuide final {
public:
    /// @brief Adds an event whose description holds words and nothing to join.
    /// @param words The words.
    /// @return This guide.
    SplitGuide& knowing(std::string words)
    {
        events_.push_back(event(1551, next_++, at(2026, 12, 7, 6, 0), 10min, "T", std::move(words)));
        return *this;
    }

    /// @brief Gets the description written for two texts, or nothing when no element is written.
    /// @param brief The short description.
    /// @param extended The extended description.
    /// @return The description as written, or nothing.
    [[nodiscard]] std::optional<std::string> desc(std::string brief, std::string extended) const
    {
        std::vector<GuideEvent> events = events_;
        events.push_back(event(1552, 1, at(2026, 12, 7, 12, 0), 10min, "T", std::move(brief)));
        events.back().details.extended_description = std::move(extended);
        const auto guide = GuideAssembler().assemble(events).value();
        const auto channel = guide.find("channel=\"8572.203.1552\">");
        const auto opened = guide.find("<desc>", channel);
        if (opened == std::string::npos || opened > guide.find("</programme>", channel)) { return std::nullopt; }
        const auto from = opened + 6;
        return guide.substr(from, guide.find("</desc>", from) - from);
    }

private:
    /// @brief The events that lend their words.
    std::vector<GuideEvent> events_;
    /// @brief The identifier of the next event.
    std::uint16_t next_ = 1;
};

/// @brief Makes a short description that fills its descriptor beside the title "T" and ends as given.
/// @param ending The end of the text.
/// @return The text.
std::string full(std::string_view ending)
{
    std::string text;
    while (text.size() < 236) { text += "0 "; }
    return text + std::string(ending);
}

} // namespace

TEST_CASE("A description is written once when the other adds nothing", "[application][guide][details]")
{
    const SplitGuide guide;
    CHECK_FALSE(guide.desc("", ""));
    CHECK_FALSE(guide.desc(" ", ""));
    CHECK_FALSE(guide.desc(" \n ", " "));
    CHECK_FALSE(guide.desc(",.", ","));
    CHECK_FALSE(guide.desc("", "\xE2\x80\xA6 - "));
    CHECK(guide.desc(",.", "Solo lungo") == "Solo lungo");
    CHECK(guide.desc("Solo breve", ".") == "Solo breve");
    CHECK(guide.desc("7", "") == "7");
    CHECK(guide.desc("\xCE\x95\xCE\xA1\xCE\xA4", "") == "\xCE\x95\xCE\xA1\xCE\xA4");
    CHECK(guide.desc("Solo breve", "") == "Solo breve");
    CHECK(guide.desc("Solo breve", " ") == "Solo breve");
    CHECK(guide.desc("", "Solo <lungo> & completo") == "Solo &lt;lungo&gt; &amp; completo");
    CHECK(guide.desc(" ", "Solo lungo") == "Solo lungo");
    CHECK(guide.desc("Una storia", "Una storia di mare") == "Una storia di mare");
    CHECK(guide.desc("Uguale", "Uguale") == "Uguale");
    CHECK(guide.desc(full("il mar"), full("il mar") + "e calmo") == full("il mar") + "e calmo");
}

TEST_CASE("A short description that only begins like a word of the long one is kept", "[application][guide][details]")
{
    const SplitGuide guide;
    CHECK(guide.desc("Film", "Filmato in Sicilia") == "Film\nFilmato in Sicilia");
    CHECK(guide.desc("Film", "Film, in Sicilia") == "Film, in Sicilia");
    CHECK(guide.desc("Citt", "Citt\xC3\xA0 aperta") == "Citt\nCitt\xC3\xA0 aperta");
}

TEST_CASE("Two descriptions of their own stand on two lines", "[application][guide][details]")
{
    const SplitGuide guide;
    CHECK(guide.desc("Commedia", "di Mario Monicelli") == "Commedia\ndi Mario Monicelli");
    CHECK(guide.desc("Interrogazioni a risposta immediata in diretta dalla Camera dei Deputati", "a cura di Rai Parlamento") ==
        "Interrogazioni a risposta immediata in diretta dalla Camera dei Deputati\na cura di Rai Parlamento");
    CHECK(guide.desc("Film del 2024", "90 minuti") == "Film del 2024\n90 minuti");
    CHECK(guide.desc("Replica", "\"Il film\"") == "Replica\n&quot;Il film&quot;");
    CHECK(guide.desc("Commedia ", "di Mario Monicelli") == "Commedia di Mario Monicelli");
    CHECK(guide.desc("Commedia\n", "di Mario Monicelli") == "Commedia\ndi Mario Monicelli");
    CHECK(guide.desc("Commedia", "\ndi Mario Monicelli") == "Commedia\ndi Mario Monicelli");
    CHECK(guide.desc("Regia di Rosi", "; replica") == "Regia di Rosi; replica");
}

TEST_CASE("The title and the short description fill their descriptor from an exact length", "[application][guide][details]")
{
    const SplitGuide guide;
    const std::string below(234, '0');
    const std::string at_bound(235, '0');
    CHECK(guide.desc(below + "x", "yz").value() == below + "xyz");
    CHECK(guide.desc(below, "9").value() == below + "\n9");
    CHECK(guide.desc(at_bound, "9").value() == at_bound + "9");
}

TEST_CASE("A cut inside a word is closed", "[application][guide][details]")
{
    const SplitGuide none;
    CHECK(none.desc(full("la squad"), "ra") == full("la squadra"));
    CHECK(none.desc(full("la citt"), "\xC3\xA0 di notte") == full("la citt\xC3\xA0 di notte"));
    CHECK(SplitGuide().knowing("tutti i giorni").desc(full("in onda tu"), "tti") == full("in onda tutti"));
    CHECK(SplitGuide().knowing("p tutti principio").desc(full("in p"), "rincipio") == full("in principio"));
    CHECK(SplitGuide().knowing("l'amore").desc(full("i l"), "ettori") == full("i lettori"));
    CHECK(SplitGuide().knowing("la Voce").desc(full("la voc"), "e di Frances") == full("la voce di Frances"));
}

TEST_CASE("A cut between two words gets back its space when the guide knows the words", "[application][guide][details]")
{
    CHECK(SplitGuide().knowing("che ora").desc(full("Carabinieri, che"), "da cento anni") == full("Carabinieri, che da cento anni"));
    CHECK(SplitGuide().knowing("i fatti").desc(full("risolvere i"), "casi") == full("risolvere i casi"));
    CHECK(SplitGuide().knowing("\xC3\x88 tardi").desc(full("la notte \xC3\xA8"), "lunga") == full("la notte \xC3\xA8 lunga"));
    CHECK(SplitGuide().knowing("nella notte").desc(full("e non crede"), "nella medicina") == full("e non crede nella medicina"));
    CHECK(SplitGuide().desc(full("e non crede"), "nella medicina") == full("e non credenella medicina"));
    CHECK(SplitGuide().knowing("con lei").desc(full("parla"), "con lui") == full("parlacon lui"));
    CHECK(SplitGuide().desc(full("per dedicarsi"), "a lei") == full("per dedicarsi a lei"));
    CHECK(SplitGuide().desc(full("la vita quotidian"), "a di tutti") == full("la vita quotidiana di tutti"));
}

TEST_CASE("A title lends its words to a cut", "[application][guide][details]")
{
    std::vector<GuideEvent> events{event(1551, 1, at(2026, 12, 7, 6, 0), 10min, "Che tempo"),
        event(1551, 2, at(2026, 12, 7, 7, 0), 10min, "T", full("Carabinieri, che"))};
    events.back().details.extended_description = "da cento anni";
    CHECK(count(GuideAssembler().assemble(events).value(), "Carabinieri, che da cento anni") == 1);
}

TEST_CASE("The halves of a cut word are not learned as words", "[application][guide][details]")
{
    std::vector<GuideEvent> events{event(1551, 1, at(2026, 12, 7, 6, 0), 10min, "T", full("in onda ric")),
        event(1551, 2, at(2026, 12, 7, 7, 0), 10min, "T", full("in onda ric"))};
    for (auto& each : events) { each.details.extended_description = "orda tutto"; }
    const auto written = GuideAssembler().assemble(events).value();
    CHECK(count(written, "in onda ricorda tutto") == 2);
}

TEST_CASE("A cut before a capital gets a space", "[application][guide][details]")
{
    const SplitGuide guide;
    CHECK(guide.desc(full("introdotti da Sveva"), "Sagramola") == full("introdotti da Sveva Sagramola"));
    CHECK(guide.desc(full("il famigerato"), "Dottore.") == full("il famigerato Dottore."));
    CHECK(guide.desc(full("la citt\xC3\xA0"), "\xC3\x88 tardi") == full("la citt\xC3\xA0 \xC3\x88 tardi"));
}

TEST_CASE("A cut after the end of a sentence keeps its line break", "[application][guide][details]")
{
    const SplitGuide guide;
    CHECK(guide.desc(full("sui canali Rai.."), "un programma") == full("sui canali Rai..\nun programma"));
    CHECK(guide.desc(full("Italiane."), "Realizzata") == full("Italiane.\nRealizzata"));
    CHECK(guide.desc(full("davvero!"), "con Mario") == full("davvero!\ncon Mario"));
    CHECK(guide.desc(full("davvero?"), "(USA, 2018)") == full("davvero?\n(USA, 2018)"));
    CHECK(guide.desc(full("la costa\xE2\x80\xA6"), "con Mario") == full("la costa\xE2\x80\xA6\ncon Mario"));
}

TEST_CASE("A cut beside punctuation takes the space the punctuation asks for", "[application][guide][details]")
{
    const SplitGuide guide;
    CHECK(guide.desc(full("al largo"), "... - 6^ stagione") == full("al largo... - 6^ stagione"));
    CHECK(guide.desc(full("al largo"), "\xE2\x80\xA6") == full("al largo\xE2\x80\xA6"));
    CHECK(guide.desc(full("la costa"), ", poi il mare") == full("la costa, poi il mare"));
    CHECK(guide.desc(full("le storie,"), "i popoli") == full("le storie, i popoli"));
    CHECK(guide.desc(full("la regia;"), "poi") == full("la regia; poi"));
    CHECK(guide.desc(full("il cast (2018)"), "con Rosi") == full("il cast (2018) con Rosi"));
    CHECK(guide.desc(full("parole"), "- di L. Manfredi") == full("parole - di L. Manfredi"));
    CHECK(guide.desc(full("il vice-"), "direttore") == full("il vice-direttore"));
    CHECK(guide.desc(full("il vice"), "-direttore") == full("il vice-direttore"));
}

TEST_CASE("A cut beside an apostrophe tells an elision from a closing quote", "[application][guide][details]")
{
    const SplitGuide guide;
    CHECK(guide.desc(full("le pagine dell'"), "Arma") == full("le pagine dell'Arma"));
    CHECK(guide.desc(full("le pagine dell\xE2\x80\x99"), "Arma") == full("le pagine dell\xE2\x80\x99" "Arma"));
    CHECK(guide.desc(full("le pagine dell"), "'Arma") == full("le pagine dell'Arma"));
    CHECK(guide.desc(full("il film 'Il Gattopardo'"), "Regia") == full("il film 'Il Gattopardo' Regia"));
    CHECK(guide.desc(full("il film \xE2\x80\x98Roma\xE2\x80\x99"), "Regia") == full("il film \xE2\x80\x98Roma\xE2\x80\x99 Regia"));
    CHECK(guide.desc(full("il film 'La vita'"), "Regia") == full("il film 'La vita' Regia"));
    CHECK(guide.desc(full("il film 'Roma' e le pagine dell'"), "Arma") == full("il film 'Roma' e le pagine dell'Arma"));
    CHECK(guide.desc(full("('Roma') poi l\xE2\x80\x99"), "Arma") == full("('Roma') poi l\xE2\x80\x99" "Arma"));
}

TEST_CASE("A cut beside a digit closes a number and nothing else", "[application][guide][details]")
{
    const SplitGuide guide;
    CHECK(guide.desc(full("gli anni dal 19"), "98 a oggi") == full("gli anni dal 1998 a oggi"));
    CHECK(guide.desc(full("girato nel 1960"), "con Elvis") == full("girato nel 1960 con Elvis"));
    CHECK(guide.desc(full("la stagione"), "13 con Tom") == full("la stagione 13 con Tom"));
}

TEST_CASE("A written guide says how many descriptions it rejoined and how many programmes have none", "[application][guide][log]")
{
    std::vector<GuideEvent> events{event(1551, 1, at(2026, 12, 7, 6, 0), 10min, "T", "che ora"),
        event(1551, 2, at(2026, 12, 7, 7, 0), 10min, "T", full("Carabinieri, che")), event(1551, 3, at(2026, 12, 7, 8, 0), 10min, "T", full("la squad")),
        event(1551, 4, at(2026, 12, 7, 9, 0), 10min, "T", ",."), event(9999, 5, at(2026, 12, 7, 9, 0), 10min, "Altrove")};
    events[1].details.extended_description = "da cento anni";
    events[2].details.extended_description = "ra";
    const std::vector channels{GuideChannel{8572, 203, ServiceId(1551), 1, "One"}};
    qvn::testing::RecordingDiagnostics diagnostics;

    REQUIRE(GuideAssembler(diagnostics).assemble(events, channels).has_value());

    CHECK(diagnostics.count(DiagnosticLevel::info, "guide.xmltv") == 1);
    CHECK(diagnostics.last_message("guide.xmltv") == "1 events belong to services the line-up does not hold and were left out.");
    const auto lines = diagnostics.lines();
    CHECK(std::ranges::any_of(lines, [](const auto& line) {
        return line.message == "The XMLTV guide was written: 4 programmes on 1 channels, 2 split descriptions rejoined (1 with a space), 1 programmes without a description.";
    }));
    CHECK(diagnostics.count(DiagnosticLevel::trace, "guide.description") == 2);
    CHECK(diagnostics.count(DiagnosticLevel::warning) == 0);
}

TEST_CASE("A guide refused for a time XMLTV cannot hold says so once, at warning", "[application][guide][log]")
{
    const std::vector events{event(1551, 1, std::chrono::sys_seconds::max() - 1s, 2s, "Overflow")};
    const std::vector channels{GuideChannel{8572, 203, ServiceId(1551), 1, "One"}};
    qvn::testing::RecordingDiagnostics diagnostics;

    CHECK_FALSE(GuideAssembler(diagnostics).assemble(events, channels).has_value());

    CHECK(diagnostics.count(DiagnosticLevel::warning, "guide.xmltv") == 1);
    CHECK(diagnostics.count(DiagnosticLevel::info) == 0);
}

TEST_CASE("An event without a title is written under the name of its channel, with one warning for all of them", "[application][guide][log]")
{
    const std::vector events{event(1551, 1, at(2026, 12, 7, 6, 0), 10min, ""), event(1551, 2, at(2026, 12, 7, 7, 0), 10min, "   "),
        event(1551, 3, at(2026, 12, 7, 8, 0), 10min, "Telegiornale"), event(1552, 4, at(2026, 12, 7, 9, 0), 10min, "")};
    const std::vector channels{GuideChannel{8572, 203, ServiceId(1551), 1, "Canale <Uno>"}, GuideChannel{8572, 203, ServiceId(1552), 2, "Due"}};
    qvn::testing::RecordingDiagnostics diagnostics;

    const auto guide = GuideAssembler(diagnostics).assemble(events, channels).value();

    CHECK(count(guide, "<title>Canale &lt;Uno&gt;</title>") == 2);
    CHECK(count(guide, "<title>Due</title>") == 1);
    CHECK(count(guide, "<title>Telegiornale</title>") == 1);
    CHECK(count(guide, "<title></title>") == 0);
    CHECK(diagnostics.count(DiagnosticLevel::warning, "guide.xmltv") == 1);
    const auto lines = diagnostics.lines();
    CHECK(std::ranges::any_of(lines, [](const auto& line) { return line.message == "3 programmes of 2 channels were broadcast without a title and carry the name of their channel."; }));
}

TEST_CASE("An event without a title on a channel without a name carries the number of the channel", "[application][guide]")
{
    const std::vector events{event(1551, 1, at(2026, 12, 7, 6, 0), 10min, ""), event(1552, 2, at(2026, 12, 7, 7, 0), 10min, "\t\r\n")};
    const std::vector channels{GuideChannel{8572, 203, ServiceId(1551), 7, ""}, GuideChannel{8572, 203, ServiceId(1552), 8, "  "}};

    const auto guide = GuideAssembler().assemble(events, channels).value();

    CHECK_THAT(guide, ContainsSubstring("<title>7</title>"));
    CHECK_THAT(guide, ContainsSubstring("<title>8</title>"));
    CHECK(count(guide, "<title></title>") == 0);
}

TEST_CASE("An event without a title in a guide without channel names carries its channel identifier", "[application][guide]")
{
    const std::vector events{event(1551, 1, at(2026, 12, 7, 6, 0), 10min, "")};

    const auto guide = GuideAssembler().assemble(events).value();

    CHECK_THAT(guide, ContainsSubstring("<title>8572.203.1551</title>"));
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
