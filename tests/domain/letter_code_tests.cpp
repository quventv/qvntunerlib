#include <catch2/catch_test_macros.hpp>

#include "../support/precondition_trap.hpp"
#include "domain/letter_code.hpp"

using namespace qvn::domain;

TEST_CASE("A country code is three capital letters and nothing else", "[domain][letter-code]")
{
    const auto italy = CountryCode::from("ITA");

    REQUIRE(italy);
    CHECK(italy->view() == "ITA");
    CHECK(italy->text() == "ITA");
    CHECK_FALSE(italy->empty());
    CHECK(CountryCode::from("ita").error() == LetterCodeError::letters);
    CHECK(CountryCode::from("IT1").error() == LetterCodeError::letters);
    CHECK(CountryCode::from("I T").error() == LetterCodeError::letters);
    CHECK(CountryCode::from("IT").error() == LetterCodeError::length);
    CHECK(CountryCode::from("ITAL").error() == LetterCodeError::length);
    CHECK(CountryCode::from("").error() == LetterCodeError::length);
}

TEST_CASE("A language code is three lower case letters, or none", "[domain][letter-code]")
{
    const auto italian = LanguageCode::from("ita");
    const auto none = LanguageCode::from("");

    REQUIRE(italian);
    CHECK(italian->view() == "ita");
    REQUIRE(none);
    CHECK(none->empty());
    CHECK(none->view().empty());
    CHECK(*none == LanguageCode{});
    CHECK(LanguageCode::from("ITA").error() == LetterCodeError::letters);
    CHECK(LanguageCode::from("it").error() == LetterCodeError::length);
    CHECK(LanguageCode::from("ita ").error() == LetterCodeError::length);
    CHECK(LanguageCode::from("it\"").error() == LetterCodeError::letters);
}

TEST_CASE("A code compares by its letters, with another code and with a text", "[domain][letter-code]")
{
    const CountryCode italy("ITA");
    const CountryCode germany("DEU");

    CHECK(italy == CountryCode::from("ITA").value());
    CHECK(italy != germany);
    CHECK(italy == "ITA");
    CHECK_FALSE(italy == "DEU");
    CHECK(LanguageCode("") == LanguageCode{});
    CHECK(LanguageCode("fra") == "fra");
}

TEST_CASE("A literal that is no code is a violated precondition", "[domain][letter-code][precondition]")
{
    const qvn::testing::PreconditionTrap trap;

    CHECK_THROWS_AS(CountryCode("ita"), qvn::testing::PreconditionViolation);
    CHECK_THROWS_AS(CountryCode(""), qvn::testing::PreconditionViolation);
    CHECK_THROWS_AS(LanguageCode("ITA"), qvn::testing::PreconditionViolation);
    CHECK_THROWS_AS(LanguageCode("fr"), qvn::testing::PreconditionViolation);
    CHECK_NOTHROW(LanguageCode(""));
}

TEST_CASE("Every refusal of a code has a name of its own", "[domain][letter-code]")
{
    CHECK(code_of(LetterCodeError::length) == "length");
    CHECK(code_of(LetterCodeError::letters) == "letters");
}
