#include <chrono>

#include <catch2/catch_test_macros.hpp>

#include "application/reception_watch.hpp"

using qvn::application::ReceptionWatch;
using namespace std::chrono_literals;

namespace {

/// @brief The instant the cases start at.
constexpr ReceptionWatch::Clock::time_point start{1h};

} // namespace

TEST_CASE("A reception is kept through a silence of exactly its patience and given up one tick later", "[application][reception]")
{
    ReceptionWatch watch(8s, start);

    CHECK_FALSE(watch.lost(start));
    CHECK_FALSE(watch.lost(start + 8s));
    CHECK(watch.lost(start + 8s + ReceptionWatch::Clock::duration(1)));
}

TEST_CASE("Packets that arrive before the patience ends start the silence again", "[application][reception]")
{
    ReceptionWatch watch(8s, start);

    watch.received(start + 7s);

    CHECK_FALSE(watch.lost(start + 15s));
    CHECK(watch.lost(start + 15s + 1ms));
}

TEST_CASE("A lost lock is waited out for the patience even while packets arrive", "[application][reception]")
{
    ReceptionWatch watch(3s, start);
    watch.sampled(false, start + 1s);
    for (auto at = start + 1s; at <= start + 4s; at += 500ms) {
        watch.received(at);
        watch.sampled(false, at);
    }

    CHECK_FALSE(watch.lost(start + 4s));
    watch.received(start + 4s + 1ms);
    CHECK(watch.lost(start + 4s + 1ms));
}

TEST_CASE("A lock regained forgets the loss, and a later loss is counted from its own first reading", "[application][reception]")
{
    ReceptionWatch watch(3s, start);
    watch.sampled(false, start);
    watch.received(start + 2s);
    watch.sampled(true, start + 2s);
    watch.received(start + 6s);
    watch.sampled(false, start + 6s);
    watch.sampled(false, start + 8s);
    watch.received(start + 9s);

    CHECK_FALSE(watch.lost(start + 9s));
    watch.received(start + 9s + 1ms);
    CHECK(watch.lost(start + 9s + 1ms));
}

TEST_CASE("No patience gives up at the first tick of silence, and a negative one counts as none", "[application][reception]")
{
    static_assert(!ReceptionWatch(0s, start).lost(start));
    static_assert(ReceptionWatch(0s, start).lost(start + ReceptionWatch::Clock::duration(1)));
    static_assert(ReceptionWatch(-5s, start).lost(start + ReceptionWatch::Clock::duration(1)));
    SUCCEED();
}

TEST_CASE("A clock read before the last packets waited nothing, and the farthest instants do not overflow", "[application][reception]")
{
    ReceptionWatch watch(8s, start);
    watch.received(start + 10s);

    CHECK_FALSE(watch.lost(start));

    constexpr auto first = ReceptionWatch::Clock::time_point::min();
    constexpr auto last = ReceptionWatch::Clock::time_point::max();
    static_assert(!ReceptionWatch(ReceptionWatch::Clock::duration::max(), last).lost(last));
    static_assert(!ReceptionWatch(8s, last).lost(first));
    static_assert(ReceptionWatch(8s, first).lost(last));
    static_assert(!ReceptionWatch(ReceptionWatch::Clock::duration::max(), first).lost(last));
    SUCCEED();
}
