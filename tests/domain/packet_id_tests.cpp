#include <cstdint>
#include <limits>

#include <catch2/catch_test_macros.hpp>

#include "../support/precondition_trap.hpp"
#include "domain/packet_id.hpp"
#include "domain/teletext_page.hpp"

using namespace qvn::domain;

TEST_CASE("A packet identifier is below 0x2000, and a value past it from outside is refused", "[domain][packet-id]")
{
    CHECK(PacketId::from(0)->value() == 0);
    CHECK(PacketId::from(0x1FFF)->value() == 0x1FFF);
    CHECK(PacketId::from(0x2000).error() == ValueError::above_range);
    CHECK(PacketId::from(std::numeric_limits<std::uint64_t>::max()).error() == ValueError::above_range);
    CHECK(PacketId(0x100) == PacketId::from(0x100).value());
    CHECK(PacketId(1) != PacketId(2));
}

TEST_CASE("A packet identifier a program builds past the limit is a violated precondition", "[domain][packet-id][precondition]")
{
    const qvn::testing::PreconditionTrap trap;

    CHECK_THROWS_AS(PacketId(0x2000), qvn::testing::PreconditionViolation);
    CHECK_NOTHROW(PacketId(0x1FFF));
}

TEST_CASE("A teletext page runs from 100 to 899", "[domain][teletext-page]")
{
    CHECK(TeletextPage::from(99).error() == ValueError::below_range);
    CHECK(TeletextPage::from(0).error() == ValueError::below_range);
    CHECK(TeletextPage::from(100)->value() == 100);
    CHECK(TeletextPage::from(899)->value() == 899);
    CHECK(TeletextPage::from(900).error() == ValueError::above_range);
    CHECK(TeletextPage::from(std::numeric_limits<std::uint64_t>::max()).error() == ValueError::above_range);
    CHECK(TeletextPage(777) == TeletextPage::from(777).value());
}

TEST_CASE("A teletext page a program builds outside its range is a violated precondition", "[domain][teletext-page][precondition]")
{
    const qvn::testing::PreconditionTrap trap;

    CHECK_THROWS_AS(TeletextPage(99), qvn::testing::PreconditionViolation);
    CHECK_THROWS_AS(TeletextPage(900), qvn::testing::PreconditionViolation);
    CHECK_NOTHROW(TeletextPage(100));
    CHECK_NOTHROW(TeletextPage(899));
}

TEST_CASE("A teletext page from a value of sixty-four bits is held to its range", "[domain][teletext]")
{
    CHECK(TeletextPage::from(std::uint64_t{1} << 40).error() == ValueError::above_range);
    CHECK(TeletextPage::from(std::numeric_limits<std::uint64_t>::max()).error() == ValueError::above_range);
}