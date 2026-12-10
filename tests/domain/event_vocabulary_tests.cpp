#include <string_view>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "domain/event_vocabulary.hpp"

using namespace qvn::domain;

namespace {

CountryCode country(std::string_view text)
{
    return CountryCode::from(text).value();
}

} // namespace

TEST_CASE("The main genres of an event are named once each, in the order they come", "[domain][vocabulary][event]")
{
    const std::vector<ContentNibble> content{{4, 1, 0}, {1, 0, 0}, {4, 2, 0}, {0, 0, 0}, {11, 0, 0}, {15, 3, 9}, {10, 0, 0}};

    const auto named = EventVocabulary().genres_of(content);

    REQUIRE(named.size() == 3);
    CHECK(named[0] == "Children's/Youth programmes");
    CHECK(named[1] == "Movie/Drama");
    CHECK(named[2] == "Leisure hobbies");
}

TEST_CASE("An event with no content has no genre", "[domain][vocabulary][event]")
{
    CHECK(EventVocabulary().genres_of({}).empty());
}

TEST_CASE("A rating that names an age is read, and one that names none is left out", "[domain][vocabulary][event]")
{
    const std::vector<ParentalRating> held{{country("ITA"), 5}, {country("DEU"), 0}, {country("ESP"), 15}, {country("FRA"), 16}, {country("GBR"), 1}};

    const auto ages = EventVocabulary().ages_of(held);

    REQUIRE(ages.size() == 3);
    CHECK(ages[0].country == "ITA");
    CHECK(ages[0].age == 8);
    CHECK(ages[1].country == "ESP");
    CHECK(ages[1].age == 18);
    CHECK(ages[2].country == "GBR");
    CHECK(ages[2].age == 4);
}