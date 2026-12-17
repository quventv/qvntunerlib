#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "adapters/tsduck/tsduck_event_wire.hpp"

using namespace qvn;
using adapters::EventDetailsWire;
using adapters::EventWireRefusal;

namespace {

/// @brief Writes an event and keeps a copy of the structure and its arrays beyond the call.
struct Written {
    /// @brief The structure.
    qvn_td_event_details wire{};
    /// @brief The genres.
    std::vector<std::uint8_t> content;
    /// @brief The ratings.
    std::vector<qvn_td_rating> ratings;
    /// @brief The components.
    std::vector<qvn_td_event_component> components;
    /// @brief The long text.
    std::string description;
    /// @brief The CRID of the series.
    std::string series;
    /// @brief The CRID of the episode.
    std::string episode;
};

/// @brief Makes an event with details.
/// @param details The details.
/// @return The event.
application::GuideEvent event_with(domain::EventDetails details)
{
    return {8572, 203, domain::ServiceId(1551), 0x1234, std::chrono::sys_seconds{}, std::chrono::seconds(60), "title", "short", std::move(details)};
}

/// @brief Writes the details of an event and keeps what the structure borrows.
/// @param event The event.
/// @return The structure and its copies.
Written write(const application::GuideEvent& event)
{
    Written written;
    EventDetailsWire().write(event, [&](const qvn_td_event_details& wire) {
        written.wire = wire;
        written.description.assign(wire.extended_description.data ? wire.extended_description.data : "", static_cast<std::size_t>(wire.extended_description.size));
        written.series.assign(wire.series_crid.data ? wire.series_crid.data : "", static_cast<std::size_t>(wire.series_crid.size));
        written.episode.assign(wire.episode_crid.data ? wire.episode_crid.data : "", static_cast<std::size_t>(wire.episode_crid.size));
        written.content.assign(wire.content, wire.content + wire.content_count * 2);
        for (std::uint64_t at = 0; at < wire.rating_count; ++at) { written.ratings.push_back(wire.ratings[at]); }
        for (std::uint64_t at = 0; at < wire.component_count; ++at) { written.components.push_back(wire.components[at]); }
    });
    // The copies stand in for the borrowed texts and arrays.
    written.wire.extended_description = {written.description.data(), written.description.size()};
    written.wire.series_crid = {written.series.data(), written.series.size()};
    written.wire.episode_crid = {written.episode.data(), written.episode.size()};
    written.wire.content = written.content.empty() ? nullptr : written.content.data();
    written.wire.ratings = written.ratings.empty() ? nullptr : written.ratings.data();
    written.wire.components = written.components.empty() ? nullptr : written.components.data();
    return written;
}

/// @brief Makes details with every field.
/// @return The details.
domain::EventDetails everything()
{
    domain::EventDetails details;
    details.extended_description = "Il testo lungo";
    details.content = {{1, 3, 7}, {10, 0, 255}};
    details.ratings = {{"ITA", 5}, {"DEU", 15}};
    details.components = {{5, 0x0B, 3, "ita"}, {2, 3, 4, ""}};
    return details;
}

} // namespace

TEST_CASE("The details of an event survive the boundary with the event they belong to", "[tsduck][wire][event]")
{
    const auto written = write(event_with(everything()));

    const auto read = EventDetailsWire().read(written.wire);

    REQUIRE(read);
    CHECK(read->network == 8572);
    CHECK(read->transport == 203);
    CHECK(read->service == 1551);
    CHECK(read->event == 0x1234);
    CHECK(read->details.extended_description == "Il testo lungo");
    CHECK((read->details.content == everything().content));
    CHECK((read->details.ratings == everything().ratings));
    CHECK((read->details.components == everything().components));
}

TEST_CASE("Only an event that has details has any to send", "[tsduck][wire][event]")
{
    domain::EventDetails text;
    text.extended_description = "x";
    domain::EventDetails genre;
    genre.content = {{1, 0, 0}};

    CHECK_FALSE(EventDetailsWire().has_details(event_with({})));
    CHECK(EventDetailsWire().has_details(event_with(text)));
    CHECK(EventDetailsWire().has_details(event_with(genre)));
}

TEST_CASE("A structure written with empty arrays points at none and counts none", "[tsduck][wire][event]")
{
    domain::EventDetails only_text;
    only_text.extended_description = "x";

    const auto written = write(event_with(only_text));

    CHECK(written.wire.size == sizeof(qvn_td_event_details));
    CHECK(written.wire.content == nullptr);
    CHECK(written.wire.content_count == 0);
    CHECK(written.wire.ratings == nullptr);
    CHECK(written.wire.components == nullptr);
    CHECK(written.wire.rating_size == sizeof(qvn_td_rating));
    CHECK(written.wire.component_size == sizeof(qvn_td_event_component));
}

TEST_CASE("Ratings and components are read by the stride the bridge declares", "[tsduck][wire][event]")
{
    constexpr std::size_t rating_stride = sizeof(qvn_td_rating) + 8;
    constexpr std::size_t component_stride = sizeof(qvn_td_event_component) + 4;
    auto written = write(event_with(everything()));
    std::vector<std::byte> ratings(written.ratings.size() * rating_stride, std::byte{0xEE});
    for (std::size_t at = 0; at < written.ratings.size(); ++at) { std::memcpy(ratings.data() + at * rating_stride, &written.ratings[at], sizeof(qvn_td_rating)); }
    std::vector<std::byte> components(written.components.size() * component_stride, std::byte{0xEE});
    for (std::size_t at = 0; at < written.components.size(); ++at) { std::memcpy(components.data() + at * component_stride, &written.components[at], sizeof(qvn_td_event_component)); }
    written.wire.ratings = reinterpret_cast<const qvn_td_rating*>(ratings.data());
    written.wire.rating_size = rating_stride;
    written.wire.components = reinterpret_cast<const qvn_td_event_component*>(components.data());
    written.wire.component_size = component_stride;

    const auto read = EventDetailsWire().read(written.wire);

    REQUIRE(read);
    CHECK((read->details.ratings == everything().ratings));
    CHECK((read->details.components == everything().components));
}

TEST_CASE("Details outside the contract are refused whole, each for its own reason", "[tsduck][wire][event]")
{
    REQUIRE(EventDetailsWire().read(write(event_with(everything())).wire));
    /// @brief A spoiled structure and the refusal expected.
    struct Case {
        /// @brief What is wrong, for the report.
        const char* what;
        /// @brief The refusal expected.
        EventWireRefusal reason;
        /// @brief Spoils the structure.
        void (*spoil)(Written&);
    };
    const Case cases[]{
        {"structure smaller than the contract", EventWireRefusal::structure_size, [](Written& w) { w.wire.size = sizeof(qvn_td_event_details) - 1; }},
        {"rating stride smaller than the contract", EventWireRefusal::entry_size, [](Written& w) { w.wire.rating_size = sizeof(qvn_td_rating) - 1; }},
        {"component stride smaller than the contract", EventWireRefusal::entry_size,
            [](Written& w) { w.wire.component_size = sizeof(qvn_td_event_component) - 1; }},
        {"rating stride past its bound", EventWireRefusal::entry_size, [](Written& w) { w.wire.rating_size = std::numeric_limits<std::uint32_t>::max(); }},
        {"component stride past its bound", EventWireRefusal::entry_size, [](Written& w) { w.wire.component_size = EventDetailsWire::longest_stride + 1; }},
        {"too many genres", EventWireRefusal::count, [](Written& w) { w.wire.content_count = EventDetailsWire::most_entries + 1; }},
        {"too many ratings", EventWireRefusal::count, [](Written& w) { w.wire.rating_count = EventDetailsWire::most_entries + 1; }},
        {"too many components", EventWireRefusal::count, [](Written& w) { w.wire.component_count = EventDetailsWire::most_entries + 1; }},
        {"genres counted but absent", EventWireRefusal::pointer, [](Written& w) { w.wire.content = nullptr; }},
        {"ratings counted but absent", EventWireRefusal::pointer, [](Written& w) { w.wire.ratings = nullptr; }},
        {"components counted but absent", EventWireRefusal::pointer, [](Written& w) { w.wire.components = nullptr; }},
        {"text counted but absent", EventWireRefusal::text, [](Written& w) { w.wire.extended_description = {nullptr, 3}; }},
        {"text beyond its bound", EventWireRefusal::text, [](Written& w) { w.wire.extended_description = {w.description.data(), 1024 * 1024 + 1}; }},
        {"a country in lower case", EventWireRefusal::country, [](Written& w) { w.ratings[0].country[0] = 'i'; w.wire.ratings = w.ratings.data(); }},
        {"a country of two letters", EventWireRefusal::country, [](Written& w) { w.ratings[0].country[2] = '\0'; w.wire.ratings = w.ratings.data(); }},
        {"a country that does not end", EventWireRefusal::country, [](Written& w) { w.ratings[0].country[3] = 'X'; w.wire.ratings = w.ratings.data(); }},
        {"a language in upper case", EventWireRefusal::language, [](Written& w) { w.components[0].language[0] = 'I'; w.wire.components = w.components.data(); }},
        {"a language of one letter", EventWireRefusal::language, [](Written& w) { w.components[0].language[1] = '\0'; w.wire.components = w.components.data(); }},
    };
    for (const auto& each : cases) {
        CAPTURE(each.what);
        auto spoiled = write(event_with(everything()));
        spoiled.wire.ratings = spoiled.ratings.data();
        spoiled.wire.components = spoiled.components.data();
        spoiled.wire.extended_description = {spoiled.description.data(), spoiled.description.size()};
        each.spoil(spoiled);

        const auto read = EventDetailsWire().read(spoiled.wire);

        REQUIRE_FALSE(read.has_value());
        CHECK(read.error() == each.reason);
    }
}

TEST_CASE("Every refusal of details has its own stable name", "[tsduck][wire][event]")
{
    CHECK(code_of(EventWireRefusal::absent) == "absent");
    CHECK(code_of(EventWireRefusal::structure_size) == "structure_size");
    CHECK(code_of(EventWireRefusal::entry_size) == "entry_size");
    CHECK(code_of(EventWireRefusal::count) == "count");
    CHECK(code_of(EventWireRefusal::pointer) == "pointer");
    CHECK(code_of(EventWireRefusal::text) == "text");
    CHECK(code_of(EventWireRefusal::country) == "country");
    CHECK(code_of(EventWireRefusal::language) == "language");
}

TEST_CASE("The CRIDs and the running status cross the wire and come back equal", "[tsduck][event][wire][crid]")
{
    auto details = everything();
    details.series_crid = "crid://example.org/series-7";
    details.episode_crid = "crid://example.org/series-7/3";
    details.running_status = domain::RunningStatus::running;

    const auto written = write(event_with(details));
    const auto read = EventDetailsWire().read(written.wire);

    CHECK(written.wire.running_status == 4);
    REQUIRE(read);
    CHECK(read->details == details);
    CHECK(sizeof(qvn_td_event_details) == 128);
}

TEST_CASE("Details of only a CRID or only a running status are worth sending, and an event with neither is not", "[tsduck][event][wire][crid]")
{
    domain::EventDetails only_status;
    only_status.running_status = domain::RunningStatus::off_air;
    domain::EventDetails only_crid;
    only_crid.episode_crid = "crid://a.b/c";

    CHECK(EventDetailsWire().has_details(event_with(only_status)));
    CHECK(EventDetailsWire().has_details(event_with(only_crid)));
    CHECK_FALSE(EventDetailsWire().has_details(event_with({})));
}

TEST_CASE("A running status outside the six, a CRID with no bytes or too long and a structure of the older size are refused", "[tsduck][event][wire][crid]")
{
    auto details = everything();
    details.series_crid = "crid://a.b/c";
    auto written = write(event_with(details));

    auto status = written;
    status.wire.running_status = 6;
    CHECK(EventDetailsWire().read(status.wire).error() == EventWireRefusal::running_status);
    status.wire.running_status = 255;
    CHECK(EventDetailsWire().read(status.wire).error() == EventWireRefusal::running_status);

    auto nowhere = written;
    nowhere.wire.series_crid = {nullptr, 4};
    CHECK(EventDetailsWire().read(nowhere.wire).error() == EventWireRefusal::text);

    const std::string long_crid(263, 'x');
    auto too_long = written;
    too_long.wire.episode_crid = {long_crid.data(), long_crid.size()};
    CHECK(EventDetailsWire().read(too_long.wire).error() == EventWireRefusal::text);
    const std::string longest(262, 'x');
    too_long.wire.episode_crid = {longest.data(), longest.size()};
    CHECK(EventDetailsWire().read(too_long.wire));

    auto older = written;
    older.wire.size = 88;
    CHECK(EventDetailsWire().read(older.wire).error() == EventWireRefusal::structure_size);
}
