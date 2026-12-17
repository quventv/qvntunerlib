#include <compare>

#include <catch2/catch_test_macros.hpp>

#include "domain/lcn.hpp"
#include "domain/service_id.hpp"
#include "refusal.hpp"

using qvn::domain::Lcn;
using qvn::domain::ServiceId;
using qvn::domain::ValueError;

TEST_CASE("A channel number is made at both edges of its ten bits", "[domain][lcn]")
{
    CHECK(Lcn::from(1).value().value() == 1);
    CHECK(Lcn::from(1023).value().value() == 1023);
}

TEST_CASE("Zero is no channel number, and eleven bits are refused", "[domain][lcn]")
{
    CHECK(refusal_of(Lcn::from(0)) == ValueError::below_range);
    CHECK(refusal_of(Lcn::from(-7)) == ValueError::below_range);
    CHECK(refusal_of(Lcn::from(1024)) == ValueError::above_range);
}

TEST_CASE("Channel numbers order as numbers, never as text", "[domain][lcn]")
{
    CHECK(Lcn::from(9).value() < Lcn::from(10).value());
    CHECK(Lcn::from(100).value() > Lcn::from(99).value());
}

TEST_CASE("Service identifiers compare by their sixteen bits", "[domain][service]")
{
    CHECK(ServiceId(0x0001) < ServiceId(0xFFFF));
    CHECK(ServiceId(711) == ServiceId(711));
}

TEST_CASE("Channel numbers compare equal, unequal and in three ways", "[domain][lcn]")
{
    const auto low = Lcn::from(7).value();
    const auto same = Lcn::from(7).value();
    const auto high = Lcn::from(8).value();

    CHECK(low == same);
    CHECK(low != high);
    CHECK(high >= low);
    CHECK((low <=> high) == std::strong_ordering::less);
    CHECK((high <=> low) == std::strong_ordering::greater);
    CHECK((low <=> same) == std::strong_ordering::equal);
}