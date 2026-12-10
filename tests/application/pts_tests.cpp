#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "application/teletext/pts.hpp"

using qvn::application::teletext::Pts;

TEST_CASE("A time stamp keeps its ticks below the range and wraps past it", "[teletext][pts]")
{
    CHECK(Pts(0).ticks() == 0);
    CHECK(Pts(Pts::range - 1).ticks() == Pts::range - 1);
    CHECK(Pts(Pts::range).ticks() == 0);
    CHECK(Pts(Pts::range + 5).ticks() == 5);
}

TEST_CASE("The ticks from an earlier stamp are counted across the turn of the counter", "[teletext][pts]")
{
    struct Case {
        std::uint64_t earlier;
        std::uint64_t later;
        std::uint64_t ticks;
    };
    const auto each = GENERATE(Case{100, 190, 90}, Case{0, 0, 0}, Case{Pts::range - 10, 20, 30}, Case{Pts::range - 1, 0, 1},
        Case{5, 4, Pts::range - 1}, Case{0, Pts::range - 1, Pts::range - 1});
    INFO(each.earlier << " -> " << each.later);

    CHECK(Pts(each.later).since(Pts(each.earlier)) == each.ticks);
}

TEST_CASE("Two stamps are equal when their ticks are", "[teletext][pts]")
{
    CHECK(Pts(7) == Pts(7 + Pts::range));
    CHECK_FALSE(Pts(7) == Pts(8));
}