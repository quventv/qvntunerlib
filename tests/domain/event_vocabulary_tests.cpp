#include <string_view>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "domain/event_vocabulary.hpp"

using namespace qvn::domain;

namespace {

/// @brief Makes a country code from a text that is one.
/// @param text The text.
/// @return The code.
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
    CHECK(named[0] == "Sports");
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

TEST_CASE("A genre is named for the levels one to ten and for no other", "[domain][vocabulary][event]")
{
    const EventVocabulary words;
    REQUIRE(words.genre(1));
    CHECK(*words.genre(1) == "Movie/Drama");
    REQUIRE(words.genre(10));
    CHECK(*words.genre(10) == "Leisure hobbies");
    CHECK_FALSE(words.genre(0));
    CHECK_FALSE(words.genre(11));
    CHECK_FALSE(words.genre(15));
    CHECK_FALSE(words.genre(255));
}

TEST_CASE("An age is the rating byte plus three for the bytes one to fifteen and none for the rest", "[domain][vocabulary][event]")
{
    const EventVocabulary words;
    CHECK(words.minimum_age(1) == 4u);
    CHECK(words.minimum_age(15) == 18u);
    CHECK_FALSE(words.minimum_age(0));
    CHECK_FALSE(words.minimum_age(16));
    CHECK_FALSE(words.minimum_age(255));
}

TEST_CASE("Ratings of one country are each read and the country points into the ratings", "[domain][vocabulary][event]")
{
    const std::vector<ParentalRating> held{{country("ITA"), 7}, {country("ITA"), 9}};
    const auto ages = EventVocabulary().ages_of(held);

    REQUIRE(ages.size() == 2);
    CHECK(ages[0].age == 10);
    CHECK(ages[1].age == 12);
    CHECK(ages[0].country.data() == held[0].country.view().data());
}
