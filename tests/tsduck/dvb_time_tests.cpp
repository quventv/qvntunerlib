#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "adapters/tsduck/dvb_time.hpp"

using namespace std::chrono_literals;
using qvn::adapters::DvbTime;

namespace {

/// @brief The bytes of a field.
using Bytes = std::vector<std::uint8_t>;

/// @brief The day the packed dates of the cases name.
const std::chrono::sys_seconds day = std::chrono::sys_days(std::chrono::year(2026) / 12 / 7);

} // namespace

TEST_CASE("An instant is a modified Julian date and three packed decimal fields", "[tsduck][time]")
{
    const Bytes bytes{0xEF, 0xC5, 0x20, 0x30, 0x15};

    CHECK(DvbTime().instant(bytes) == day + 20h + 30min + 15s);
}

TEST_CASE("The first and last second of a day, and the epoch itself", "[tsduck][time]")
{
    CHECK(DvbTime().instant(Bytes{0xEF, 0xC5, 0x00, 0x00, 0x00}) == day);
    CHECK(DvbTime().instant(Bytes{0xEF, 0xC5, 0x23, 0x59, 0x59}) == day + 23h + 59min + 59s);
    CHECK(DvbTime().instant(Bytes{0x9E, 0x8B, 0x00, 0x00, 0x00}) == std::chrono::sys_days(std::chrono::days(0x9E8B - 40587)));
}

TEST_CASE("A date before the epoch is a negative instant, not a refusal", "[tsduck][time]")
{
    const auto before = DvbTime().instant(Bytes{0x00, 0x00, 0x12, 0x00, 0x00});

    REQUIRE(before);
    CHECK(before->time_since_epoch().count() < 0);
}

TEST_CASE("A field that is not decimal or is out of range refuses the whole instant", "[tsduck][time]")
{
    for (const Bytes& bytes : {Bytes{0xEF, 0xC5, 0x24, 0x00, 0x00}, Bytes{0xEF, 0xC5, 0x1A, 0x00, 0x00}, Bytes{0xEF, 0xC5, 0x10, 0x60, 0x00},
             Bytes{0xEF, 0xC5, 0x10, 0x00, 0x60}, Bytes{0xEF, 0xC5, 0x10, 0xA0, 0x00}, Bytes{0xEF, 0xC5, 0xFF, 0xFF, 0xFF}}) {
        CHECK_FALSE(DvbTime().instant(bytes).has_value());
    }
}

TEST_CASE("A length may run to ninety-nine hours and a time of day only to twenty-three", "[tsduck][time]")
{
    const Bytes long_one{0x99, 0x59, 0x59};
    const Bytes hours{0x24, 0x00, 0x00};

    CHECK(DvbTime().length(long_one) == 99h + 59min + 59s);
    CHECK_FALSE(DvbTime().time_of_day(hours).has_value());
    CHECK(DvbTime().length(hours) == 24h);
    CHECK_FALSE(DvbTime().length(Bytes{0x00, 0x00, 0x7A}).has_value());
    CHECK(DvbTime().time_of_day(Bytes{0x23, 0x59, 0x59}) == 23h + 59min + 59s);
}

TEST_CASE("Too few bytes refuse a time, a length and an instant instead of reading past them", "[tsduck][time]")
{
    const Bytes five{0xEF, 0xC5, 0x20, 0x30, 0x15};
    for (std::size_t size : {0u, 1u, 2u}) {
        CAPTURE(size);
        CHECK_FALSE(DvbTime().time_of_day(std::span(five).subspan(2, size)).has_value());
        CHECK_FALSE(DvbTime().length(std::span(five).subspan(2, size)).has_value());
    }
    for (std::size_t size : {0u, 1u, 2u, 3u, 4u}) {
        CAPTURE(size);
        CHECK_FALSE(DvbTime().instant(std::span(five).first(size)).has_value());
    }
    CHECK(DvbTime().time_of_day(std::span(five).subspan(2, 3)) == 20h + 30min + 15s);
    CHECK(DvbTime().instant(five).has_value());
}