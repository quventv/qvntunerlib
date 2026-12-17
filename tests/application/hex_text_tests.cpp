#include <cstdint>
#include <string>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "application/hex_text.hpp"

using qvn::application::HexText;

TEST_CASE("A number in hexadecimal digits is read whole or not at all", "[hex]")
{
    CHECK(HexText("ff").as<std::uint8_t>().value_or(0) == 0xFF);
    CHECK(HexText("A5").as<std::uint8_t>().value_or(0) == 0xA5);
    CHECK(HexText("0a0b").as<std::uint16_t>().value_or(0) == 0x0A0B);
    CHECK(HexText("0").as<std::uint16_t>().value_or(9) == 0);
    const auto bad = GENERATE(as<std::string>{}, "", "g1", "1g", " 1", "1 ", "+1", "-1", "0x1", "100", "1.0");
    INFO(bad);
    CHECK_FALSE(HexText(bad).as<std::uint8_t>().has_value());
}

TEST_CASE("A number too large for the type is refused", "[hex]")
{
    CHECK_FALSE(HexText("10000").as<std::uint16_t>().has_value());
    CHECK(HexText("ffff").as<std::uint16_t>().value_or(0) == 0xFFFF);
}