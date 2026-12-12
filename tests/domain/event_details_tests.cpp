#include <array>
#include <cstdint>
#include <functional>
#include <set>
#include <string_view>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "domain/event_details.hpp"

using namespace qvn::domain;

namespace {

/// @brief Every way to make one part of the details differ from a default value.
std::vector<std::function<void(EventDetails&)>> touches()
{
    return {
        [](EventDetails& details) { details.extended_description = "x"; },
        [](EventDetails& details) { details.content.push_back({1, 0, 0}); },
        [](EventDetails& details) { details.ratings.push_back({CountryCode("ITA"), 5}); },
        [](EventDetails& details) { details.components.push_back({1, 2, 3, LanguageCode("ita")}); },
        [](EventDetails& details) { details.series_crid = "crid://a/b"; },
        [](EventDetails& details) { details.episode_crid = "crid://a/c"; },
        [](EventDetails& details) { details.running_status = RunningStatus::running; },
    };
}

} // namespace

TEST_CASE("The three bits of a running status are read, and the reserved values read as undefined", "[domain][event]")
{
    const std::array<RunningStatus, 8> expected{RunningStatus::undefined, RunningStatus::not_running, RunningStatus::starts_soon, RunningStatus::paused,
        RunningStatus::running, RunningStatus::off_air, RunningStatus::undefined, RunningStatus::undefined};

    for (unsigned bits = 0; bits < expected.size(); ++bits) {
        CHECK(running_status_of(static_cast<std::uint8_t>(bits)) == expected[bits]);
    }
}

TEST_CASE("The bits above the three of a running status are ignored", "[domain][event]")
{
    for (unsigned bits = 8; bits <= 255; ++bits) {
        CAPTURE(bits);
        CHECK(running_status_of(static_cast<std::uint8_t>(bits)) == running_status_of(static_cast<std::uint8_t>(bits & 0x07)));
    }
}

TEST_CASE("Every running status has a name of its own", "[domain][event]")
{
    std::set<std::string_view> seen;

    for (const auto status : {RunningStatus::undefined, RunningStatus::not_running, RunningStatus::starts_soon, RunningStatus::paused, RunningStatus::running,
             RunningStatus::off_air}) {
        const auto name = code_of(status);
        CHECK_FALSE(name.empty());
        CHECK(seen.insert(name).second);
    }
    CHECK(code_of(RunningStatus::off_air) == "off_air");
}

TEST_CASE("Details are empty until any one part holds something", "[domain][event]")
{
    CHECK(EventDetails{}.empty());

    for (const auto& touch : touches()) {
        EventDetails details;
        touch(details);
        CHECK_FALSE(details.empty());
    }
}

TEST_CASE("Details are equal only when every part is equal", "[domain][event]")
{
    CHECK(EventDetails{} == EventDetails{});

    for (const auto& touch : touches()) {
        EventDetails changed;
        touch(changed);
        CHECK(changed != EventDetails{});
        EventDetails again;
        touch(again);
        CHECK(changed == again);
    }
}

TEST_CASE("Two genres, ratings and components that differ in one field are not equal", "[domain][event]")
{
    CHECK(ContentNibble{1, 2, 3} == ContentNibble{1, 2, 3});
    CHECK(ContentNibble{1, 2, 3} != ContentNibble{1, 2, 4});
    CHECK(ContentNibble{1, 2, 3} != ContentNibble{2, 2, 3});
    CHECK(ParentalRating{CountryCode("ITA"), 5} != ParentalRating{CountryCode("ITA"), 6});
    CHECK(ParentalRating{CountryCode("ITA"), 5} != ParentalRating{CountryCode("DEU"), 5});
    CHECK(EventComponent{1, 2, 3, LanguageCode("ita")} != EventComponent{1, 2, 3, LanguageCode("fra")});
    CHECK(EventComponent{1, 2, 3, LanguageCode("ita")} != EventComponent{1, 2, 4, LanguageCode("ita")});
    CHECK(EventComponent{1, 2, 3, LanguageCode("ita")} == EventComponent{1, 2, 3, LanguageCode("ita")});
}