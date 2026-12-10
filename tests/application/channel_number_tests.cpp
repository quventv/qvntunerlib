#include <string>

#include <catch2/catch_test_macros.hpp>

#include "application/channel_number.hpp"

using qvn::application::ChannelNumber;
using qvn::application::ChannelNumberError;

TEST_CASE("A channel number is read from digits alone, within ten characters and thirty-two bits", "[application][channel-number]")
{
    const auto one = ChannelNumber::from_text("1");
    const auto leading_zero = ChannelNumber::from_text("01");
    const auto largest = ChannelNumber::from_text("4294967295");

    REQUIRE(one);
    CHECK(one->value() == 1);
    REQUIRE(leading_zero);
    CHECK(leading_zero->value() == 1);
    REQUIRE(largest);
    CHECK(largest->value() == 4294967295u);
}

TEST_CASE("A text that is no channel number says whether its digits or its range are wrong", "[application][channel-number]")
{
    const auto refusal = [](const std::string& text) { return ChannelNumber::from_text(text).error(); };

    CHECK(refusal("0") == ChannelNumberError::range);
    CHECK(refusal("0000000000") == ChannelNumberError::range);
    CHECK(refusal("4294967296") == ChannelNumberError::range);
    CHECK(refusal("9999999999") == ChannelNumberError::range);
    CHECK(refusal("") == ChannelNumberError::digits);
    CHECK(refusal("00000000001") == ChannelNumberError::digits);
    CHECK(refusal("12345678901") == ChannelNumberError::digits);
    CHECK(refusal("-1") == ChannelNumberError::digits);
    CHECK(refusal("+1") == ChannelNumberError::digits);
    CHECK(refusal(" 1") == ChannelNumberError::digits);
    CHECK(refusal("1a") == ChannelNumberError::digits);
    CHECK(refusal("1.5") == ChannelNumberError::digits);
}
