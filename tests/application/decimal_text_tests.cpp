#include <catch2/catch_test_macros.hpp>
#include <cstdint>

#include "application/decimal_text.hpp"

using qvn::application::DecimalError;
using qvn::application::read_decimal;

TEST_CASE("A decimal text is read whole or refused", "[decimal]")
{
    CHECK(read_decimal<std::uint8_t>("0") == 0);
    CHECK(read_decimal<std::uint8_t>("255") == 255);
    CHECK(read_decimal<std::uint8_t>("007") == 7);
    CHECK(read_decimal<std::uint64_t>("18446744073709551615") == 18446744073709551615ULL);
    CHECK(read_decimal<int>("2147483647") == 2147483647);
}

TEST_CASE("A decimal that does not fit is a range error and anything else a syntax error", "[decimal]")
{
    CHECK(read_decimal<std::uint8_t>("256").error() == DecimalError::range);
    CHECK(read_decimal<std::uint64_t>("18446744073709551616").error() == DecimalError::range);
    CHECK(read_decimal<int>("2147483648").error() == DecimalError::range);
    for (const std::string_view text : {"", " 1", "1 ", "+1", "-1", "0x1", "1e3", "1.0", "a", "1a", "\xD9\xA1"}) {
        INFO(text);
        CHECK(read_decimal<std::uint32_t>(text).error() == DecimalError::syntax);
    }
}
