#include <cstdint>
#include <string_view>

#include <catch2/catch_test_macros.hpp>

#include "application/decimal_text.hpp"

using qvn::application::DecimalError;
using qvn::application::DecimalText;

namespace {

/// @brief Reads a decimal text that must be accepted.
/// @tparam Integer The type to read.
/// @param text The text.
/// @return The number.
template <typename Integer>
Integer read(std::string_view text)
{
    const auto parsed = DecimalText(text).as<Integer>();
    REQUIRE(parsed.has_value());
    return *parsed;
}

} // namespace

TEST_CASE("A decimal text is read whole or refused", "[decimal]")
{
    CHECK(read<std::uint8_t>("0") == 0);
    CHECK(read<std::uint8_t>("255") == 255);
    CHECK(read<std::uint8_t>("007") == 7);
    CHECK(read<std::uint64_t>("18446744073709551615") == 18446744073709551615ULL);
    CHECK(read<int>("2147483647") == 2147483647);
}

TEST_CASE("A decimal that does not fit is a range error and anything else a syntax error", "[decimal]")
{
    CHECK(DecimalText("256").as<std::uint8_t>().error() == DecimalError::range);
    CHECK(DecimalText("18446744073709551616").as<std::uint64_t>().error() == DecimalError::range);
    CHECK(DecimalText("2147483648").as<int>().error() == DecimalError::range);
    for (const std::string_view text : {"", " 1", "1 ", "+1", "-1", "0x1", "1e3", "1.0", "a", "1a", "\xD9\xA1"}) {
        INFO(text);
        CHECK(DecimalText(text).as<std::uint32_t>().error() == DecimalError::syntax);
    }
}
