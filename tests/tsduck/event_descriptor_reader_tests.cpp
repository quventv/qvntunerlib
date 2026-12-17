#include <algorithm>
#include <cstdint>
#include <initializer_list>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "../support/recording_diagnostics.hpp"
#include "adapters/tsduck/event_descriptor_reader.hpp"

using namespace qvn;
using adapters::DescriptorView;
using adapters::EventDescriptorReader;

namespace {

/// @brief The bytes of a descriptor.
using Bytes = std::vector<std::uint8_t>;

/// @brief Turns bytes into the text they spell, and counts how often it was asked.
struct Spelling {
    /// @brief Makes the decoder that spells the bytes and counts the calls.
    /// @return The decoder.
    adapters::TextDecoder decoder() { return [this](std::span<const std::uint8_t> bytes) { ++calls; return std::string(bytes.begin(), bytes.end()); }; }
    /// @brief How often a text was asked.
    unsigned calls = 0;
};

/// @brief Makes a descriptor.
/// @param tag The tag.
/// @param body The body.
/// @return The bytes.
Bytes descriptor(std::uint8_t tag, const Bytes& body)
{
    Bytes bytes{tag, static_cast<std::uint8_t>(body.size())};
    bytes.insert(bytes.end(), body.begin(), body.end());
    return bytes;
}

/// @brief Spells a text as bytes.
/// @param written The text.
/// @return The bytes.
Bytes text(const std::string& written) { return Bytes(written.begin(), written.end()); }

/// @brief Joins the bytes of several descriptors.
/// @param parts The descriptors.
/// @return The loop.
Bytes join(std::initializer_list<Bytes> parts)
{
    Bytes all;
    for (const auto& each : parts) { all.insert(all.end(), each.begin(), each.end()); }
    return all;
}

/// @brief Makes a short event descriptor.
/// @param language The language.
/// @param title The title.
/// @param description The short description.
/// @return The descriptor.
Bytes short_event(const std::string& language, const std::string& title, const std::string& description)
{
    Bytes body = text(language);
    body.push_back(static_cast<std::uint8_t>(title.size()));
    const auto name = text(title);
    body.insert(body.end(), name.begin(), name.end());
    body.push_back(static_cast<std::uint8_t>(description.size()));
    const auto words = text(description);
    body.insert(body.end(), words.begin(), words.end());
    return descriptor(0x4D, body);
}

/// @brief Makes an extended event descriptor.
/// @param number The number of the piece.
/// @param last The number of the last piece.
/// @param language The language.
/// @param items The items.
/// @param words The text of the piece.
/// @return The descriptor.
Bytes extended_event(std::uint8_t number, std::uint8_t last, const std::string& language, const std::string& items, const std::string& words)
{
    Bytes body{static_cast<std::uint8_t>((number << 4) | last)};
    const auto code = text(language);
    body.insert(body.end(), code.begin(), code.end());
    body.push_back(static_cast<std::uint8_t>(items.size()));
    const auto listed = text(items);
    body.insert(body.end(), listed.begin(), listed.end());
    body.push_back(static_cast<std::uint8_t>(words.size()));
    const auto spelled = text(words);
    body.insert(body.end(), spelled.begin(), spelled.end());
    return descriptor(0x4E, body);
}

/// @brief Reads a loop of descriptors.
/// @param loop The loop.
/// @param spelling The decoder of the texts.
/// @return The reading.
adapters::EventReading read(const Bytes& loop, Spelling& spelling)
{
    const auto split = adapters::split_descriptors(loop);
    return EventDescriptorReader(spelling.decoder()).read(split.descriptors);
}

/// @brief Makes one inline entry of a content identifier descriptor.
Bytes inline_crid(std::uint8_t type, const std::string& written)
{
    Bytes entry{static_cast<std::uint8_t>(type << 2), static_cast<std::uint8_t>(written.size())};
    const auto spelled = text(written);
    entry.insert(entry.end(), spelled.begin(), spelled.end());
    return entry;
}

} // namespace

TEST_CASE("The short event gives the title and the short description, and the first whole one wins", "[tsduck][event]")
{
    Spelling spelling;

    const auto reading = read(join({short_event("ita", "Telegiornale", "Le notizie"), short_event("eng", "News", "The news")}), spelling);

    CHECK(reading.title == "Telegiornale");
    CHECK(reading.description == "Le notizie");
    CHECK(reading.details.empty());
}

TEST_CASE("A short event whose lengths overrun its body is passed over for the next whole one", "[tsduck][event]")
{
    Spelling spelling;
    const Bytes torn = descriptor(0x4D, Bytes{'i', 't', 'a', 9, 'a', 'b'});
    const Bytes torn_text = descriptor(0x4D, Bytes{'i', 't', 'a', 1, 'a', 9, 'b'});
    const Bytes short_body = descriptor(0x4D, Bytes{'i', 't', 'a', 0});

    const auto reading = read(join({torn, torn_text, short_body, short_event("ita", "Dopo", "")}), spelling);

    CHECK(reading.title == "Dopo");
    CHECK(reading.description.empty());
}

TEST_CASE("An event with no short event has no title and the long text still comes", "[tsduck][event]")
{
    Spelling spelling;

    const auto reading = read(extended_event(0, 0, "ita", "", "Solo il testo lungo"), spelling);

    CHECK(reading.title.empty());
    CHECK(reading.description.empty());
    CHECK(reading.details.extended_description == "Solo il testo lungo");
}

TEST_CASE("The long description joins its pieces in their order, whatever the order they arrive in", "[tsduck][event]")
{
    Spelling spelling;

    const auto reading = read(join({extended_event(2, 2, "ita", "", "terzo."), extended_event(0, 2, "ita", "", "primo, "), extended_event(1, 2, "ita", "", "secondo, ")}), spelling);

    CHECK(reading.details.extended_description == "primo, secondo, terzo.");
}

TEST_CASE("A piece repeated or numbered past a gap does not enter the long description", "[tsduck][event]")
{
    Spelling spelling;

    const auto repeated = read(join({extended_event(0, 1, "ita", "", "uno "), extended_event(0, 1, "ita", "", "ancora uno "), extended_event(1, 1, "ita", "", "due")}), spelling);
    const auto gap = read(join({extended_event(0, 3, "ita", "", "uno "), extended_event(1, 3, "ita", "", "due "), extended_event(3, 3, "ita", "", "quattro")}), spelling);
    const auto no_start = read(join({extended_event(1, 1, "ita", "", "solo il secondo")}), spelling);

    CHECK(repeated.details.extended_description == "uno due");
    CHECK(gap.details.extended_description == "uno due ");
    CHECK(no_start.details.extended_description.empty());
}

TEST_CASE("The long description follows the language of the short event, else the first one", "[tsduck][event]")
{
    Spelling spelling;
    const Bytes both = join({extended_event(0, 0, "eng", "", "english"), extended_event(0, 0, "ita", "", "italiano")});

    const auto italian = read(join({short_event("ita", "T", "D"), both}), spelling);
    const auto other = read(join({short_event("fra", "T", "D"), both}), spelling);
    const auto none = read(both, spelling);

    CHECK(italian.details.extended_description == "italiano");
    CHECK(other.details.extended_description == "english");
    CHECK(none.details.extended_description == "english");
}

TEST_CASE("The items of an extended event are not part of its text and a body that overruns adds nothing", "[tsduck][event]")
{
    Spelling spelling;
    const Bytes torn_items = descriptor(0x4E, Bytes{0x00, 'i', 't', 'a', 9, 'x'});
    const Bytes torn_text = descriptor(0x4E, Bytes{0x00, 'i', 't', 'a', 0, 9, 'x'});
    const Bytes short_body = descriptor(0x4E, Bytes{0x00, 'i', 't', 'a', 0});

    const auto reading = read(join({torn_items, torn_text, short_body, extended_event(0, 0, "ita", "regia:Rossi", "testo")}), spelling);

    CHECK(reading.details.extended_description == "testo");
}

TEST_CASE("Content descriptors give a genre for each pair of bytes and drop a trailing byte", "[tsduck][event]")
{
    Spelling spelling;

    const auto reading = read(join({descriptor(0x54, Bytes{0x13, 0x07, 0xA0, 0xFF, 0x40}), descriptor(0x54, Bytes{0x20, 0x00})}), spelling);

    using domain::ContentNibble;
    CHECK((reading.details.content == std::vector<ContentNibble>{{1, 3, 7}, {10, 0, 255}, {2, 0, 0}}));
}

TEST_CASE("Parental ratings give a country in upper case and skip an entry that is not letters", "[tsduck][event]")
{
    Spelling spelling;

    const auto reading = read(descriptor(0x55, Bytes{'i', 't', 'a', 0x05, 'D', 'E', 'U', 0x0F, '1', '2', '3', 0x04, 'F', 'R', 'A', 0x00, 'x'}), spelling);

    using domain::ParentalRating;
    CHECK((reading.details.ratings == std::vector<ParentalRating>{{"ITA", 5}, {"DEU", 15}, {"FRA", 0}}));
}

TEST_CASE("Components give their kind, type, tag and language, and a short body gives nothing", "[tsduck][event]")
{
    Spelling spelling;
    const Bytes whole = descriptor(0x50, Bytes{0xF5, 0x0B, 0x03, 'i', 't', 'a', 'H', 'D'});
    const Bytes unlettered = descriptor(0x50, Bytes{0x02, 0x03, 0x04, '1', '2', '3'});
    const Bytes torn = descriptor(0x50, Bytes{0x02, 0x03, 0x04, 'i', 't'});

    const auto reading = read(join({whole, unlettered, torn}), spelling);

    using domain::EventComponent;
    CHECK((reading.details.components == std::vector<EventComponent>{{5, 0x0B, 3, "ita"}, {2, 3, 4, ""}}));
}

TEST_CASE("Descriptors of other kinds are ignored and an empty loop reads as an empty event", "[tsduck][event]")
{
    Spelling spelling;

    const auto ignored = read(join({descriptor(0x0A, Bytes{'i', 't', 'a', 0}), descriptor(0xE0, Bytes{1, 2, 3})}), spelling);
    const auto empty = read({}, spelling);

    CHECK(ignored.title.empty());
    CHECK(ignored.details.empty());
    CHECK(empty.title.empty());
    CHECK(empty.details.empty());
}

TEST_CASE("The text decoder is asked for each text a descriptor holds and only for those", "[tsduck][event]")
{
    Spelling spelling;

    static_cast<void>(read(join({short_event("ita", "A", "B"), extended_event(0, 0, "ita", "", "C"), descriptor(0x54, Bytes{0x10, 0x00})}), spelling));

    CHECK(spelling.calls == 3);
}

TEST_CASE("The handler table answers to each event descriptor tag once", "[tsduck][event]")
{
    Spelling spelling;
    auto tags = EventDescriptorReader(spelling.decoder()).handled_tags();
    std::ranges::sort(tags);

    CHECK(tags == std::vector<std::uint8_t>{0x4D, 0x4E, 0x50, 0x54, 0x55, 0x76});
}

TEST_CASE("Each descriptor or entry the handlers leave out is counted and has a trace line", "[tsduck][event][counts]")
{
    Spelling spelling;
    qvn::testing::RecordingDiagnostics diagnostics;
    const Bytes torn = descriptor(0x4D, Bytes{'i', 't', 'a', 9, 'a', 'b'});
    const Bytes torn_text = descriptor(0x4D, Bytes{'i', 't', 'a', 1, 'a', 9, 'b'});
    const Bytes short_body = descriptor(0x4D, Bytes{'i', 't', 'a', 0});
    const Bytes torn_extended = descriptor(0x4E, Bytes{0x00, 'i', 't', 'a'});
    const Bytes torn_component = descriptor(0x50, Bytes{0x02, 0x03, 0x04, 'i', 't'});
    const Bytes odd_content = descriptor(0x54, Bytes{0x13, 0x07, 0x20});
    const Bytes ratings = descriptor(0x55, Bytes{'i', 't', 'a', 0x05, '1', '2', '3', 0x0F, 'x'});
    const auto loop = join({torn, torn_text, short_body, torn_extended, torn_component, odd_content, ratings, short_event("ita", "Dopo", "")});
    const auto split = adapters::split_descriptors(loop);

    const auto reading = EventDescriptorReader(spelling.decoder(), diagnostics).read(split.descriptors);

    CHECK(reading.skipped == 6);
    CHECK(reading.truncated == 2);
    CHECK(diagnostics.count(application::DiagnosticLevel::trace, "event.descriptor") == 8);
    CHECK(reading.title == "Dopo");
}

TEST_CASE("A loop that is whole counts nothing and writes nothing", "[tsduck][event][counts]")
{
    Spelling spelling;
    qvn::testing::RecordingDiagnostics diagnostics;
    const auto loop = short_event("ita", "Titolo", "Testo");
    const auto split = adapters::split_descriptors(loop);

    const auto reading = EventDescriptorReader(spelling.decoder(), diagnostics).read(split.descriptors);

    CHECK(reading.skipped == 0);
    CHECK(reading.truncated == 0);
    CHECK(diagnostics.lines().empty());
}

TEST_CASE("The content identifier gives the CRID of the series and of the episode, the first of each kind", "[tsduck][event][crid]")
{
    Spelling spelling;
    const Bytes both = join({inline_crid(0x02, "example.org/series-7"), inline_crid(0x01, "example.org/series-7/3")});
    const Bytes later = join({inline_crid(0x02, "other.org/s"), inline_crid(0x01, "other.org/e")});

    const auto reading = read(join({descriptor(0x76, both), descriptor(0x76, later)}), spelling);

    CHECK(reading.details.series_crid == "crid://example.org/series-7");
    CHECK(reading.details.episode_crid == "crid://example.org/series-7/3");
    CHECK(reading.skipped == 0);
    CHECK(reading.truncated == 0);
}

TEST_CASE("A CRID of another type or of no length gives nothing, and a CRID given by reference is left out", "[tsduck][event][crid]")
{
    Spelling spelling;
    const Bytes recommendation = inline_crid(0x03, "example.org/recommended");
    const Bytes empty = inline_crid(0x01, "");
    const Bytes reference{static_cast<std::uint8_t>((0x01 << 2) | 1), 0x12, 0x34};

    const auto reading = read(join({descriptor(0x76, join({recommendation, empty, reference, inline_crid(0x02, "example.org/s")}))}), spelling);

    CHECK(reading.details.series_crid == "crid://example.org/s");
    CHECK(reading.details.episode_crid.empty());
    CHECK(reading.skipped == 1);
}

TEST_CASE("A content identifier that ends inside an entry keeps the entries before it and counts the cut", "[tsduck][event][crid]")
{
    Spelling spelling;
    const Bytes torn{static_cast<std::uint8_t>(0x01 << 2), 9, 'a', 'b'};
    const Bytes reserved_location{static_cast<std::uint8_t>((0x01 << 2) | 2), 0};
    const Bytes lone_byte{static_cast<std::uint8_t>(0x01 << 2)};

    const auto cut = read(descriptor(0x76, join({inline_crid(0x02, "a.b/s"), torn})), spelling);
    CHECK(cut.details.series_crid == "crid://a.b/s");
    CHECK(cut.details.episode_crid.empty());
    CHECK(cut.truncated == 1);

    // A reserved location is left out, not cut short.
    const auto reserved = read(descriptor(0x76, join({inline_crid(0x02, "a.b/s"), reserved_location})), spelling);
    CHECK(reserved.details.series_crid == "crid://a.b/s");
    CHECK(reserved.skipped == 1);
    CHECK(reserved.truncated == 0);
    const Bytes short_reference{static_cast<std::uint8_t>((0x01 << 2) | 1)};
    CHECK(read(descriptor(0x76, short_reference), spelling).truncated == 1);
    CHECK(read(descriptor(0x76, lone_byte), spelling).truncated == 1);
    CHECK(read(descriptor(0x76, Bytes{}), spelling).details.empty());
}

TEST_CASE("An entry of a reserved location and an entry cut short are told apart in the log, each with a warning of its own", "[tsduck][event][crid][logging]")
{
    using qvn::application::DiagnosticLevel;
    Spelling spelling;
    const Bytes reserved_location{static_cast<std::uint8_t>((0x01 << 2) | 3), 0};
    const Bytes cut{static_cast<std::uint8_t>(0x01 << 2), 9, 'a'};

    qvn::testing::RecordingDiagnostics reserved;
    const auto reserved_bytes = descriptor(0x76, join({inline_crid(0x02, "a.b/s"), reserved_location}));
    const auto first = adapters::split_descriptors(reserved_bytes);
    static_cast<void>(EventDescriptorReader(spelling.decoder(), reserved).read(first.descriptors));
    CHECK(reserved.count(DiagnosticLevel::warning, "event.crid_reserved") == 1);
    CHECK(reserved.count(DiagnosticLevel::warning, "event.crid_truncated") == 0);

    qvn::testing::RecordingDiagnostics torn;
    const auto torn_bytes = descriptor(0x76, join({inline_crid(0x02, "a.b/s"), cut}));
    const auto second = adapters::split_descriptors(torn_bytes);
    static_cast<void>(EventDescriptorReader(spelling.decoder(), torn).read(second.descriptors));
    CHECK(torn.count(DiagnosticLevel::warning, "event.crid_truncated") == 1);
    CHECK(torn.count(DiagnosticLevel::warning, "event.crid_reserved") == 0);
}

TEST_CASE("The longest CRID a descriptor can hold is read whole", "[tsduck][event][crid]")
{
    Spelling spelling;
    const std::string longest(253, 'x');

    const auto reading = read(descriptor(0x76, inline_crid(0x01, longest)), spelling);

    CHECK(reading.details.episode_crid == "crid://" + longest);
}

TEST_CASE("A CRID read is one debug line, and an entry cut short is one warning that leaves the entries before it", "[tsduck][event][crid][logging]")
{
    qvn::testing::RecordingDiagnostics diagnostics;
    Spelling spelling;
    const Bytes torn_entry{0x04, 0x20, 'x'};
    const Bytes loop = descriptor(0x76, join({inline_crid(0x02, "example.org/series-7"), torn_entry}));
    const auto split = adapters::split_descriptors(loop);

    const auto reading = EventDescriptorReader(spelling.decoder(), diagnostics).read(split.descriptors);

    CHECK(reading.details.series_crid == "crid://example.org/series-7");
    CHECK(reading.details.episode_crid.empty());
    CHECK(diagnostics.count(qvn::application::DiagnosticLevel::debug, "event.crid") == 1);
    CHECK(diagnostics.count(qvn::application::DiagnosticLevel::warning, "event.crid_truncated") == 1);
    CHECK(diagnostics.count(qvn::application::DiagnosticLevel::error) == 0);
    // The text of a CRID never reaches the log.
    for (const auto& line : diagnostics.lines()) { CHECK(line.message.find("example.org") == std::string::npos); }
}
