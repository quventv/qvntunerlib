#include <chrono>

#include <catch2/catch_test_macros.hpp>

#include "application/rate_window.hpp"

using qvn::application::RateWindow;
using namespace std::chrono_literals;

namespace {

/// @brief The instant the cases start at.
constexpr RateWindow::Clock::time_point start{1h};
/// @brief The shortest time the clock tells apart.
constexpr RateWindow::Clock::duration tick{1};

} // namespace

TEST_CASE("A window admits its limit and no more until its length has passed", "[application][rate]")
{
    RateWindow window(2, 1s);

    CHECK(window.admit(start));
    CHECK(window.admit(start + 999ms));
    CHECK_FALSE(window.admit(start + 999ms));
    CHECK_FALSE(window.admit(start + 1s - tick));
    CHECK(window.admit(start + 1s));
    CHECK(window.admit(start + 1s));
    CHECK_FALSE(window.admit(start + 2s - tick));
    CHECK(window.admit(start + 2s));
}

TEST_CASE("A refused event does not hold the next window back", "[application][rate]")
{
    RateWindow window(1, 1s);
    REQUIRE(window.admit(start));
    for (auto at = start; at < start + 1s; at += 100ms) {
        CHECK_FALSE(window.admit(at));
    }

    CHECK(window.admit(start + 1s));
}

TEST_CASE("A window without limit admits nothing, and one without length never starts again", "[application][rate]")
{
    static_assert([] { RateWindow none(0, 1s); return !none.admit(start) && !none.admit(start + 5s); }());
    static_assert([] { RateWindow once(1, 0s); return once.admit(start) && !once.admit(start + 24h); }());
    static_assert([] { RateWindow backwards(1, -1s); return backwards.admit(start) && !backwards.admit(start + 24h); }());
    SUCCEED();
}

TEST_CASE("A clock read before the window opened starts no new window, and the farthest instants do not overflow", "[application][rate]")
{
    static_assert([] {
        RateWindow window(1, 1s);
        return window.admit(start) && !window.admit(start - 10s) && window.admit(start + 1s);
    }());
    static_assert([] {
        RateWindow window(1, 1s);
        return window.admit(RateWindow::Clock::time_point::min()) && window.admit(RateWindow::Clock::time_point::max());
    }());
    static_assert([] {
        RateWindow window(1, RateWindow::Clock::duration::max());
        return window.admit(RateWindow::Clock::time_point::min()) && window.admit(RateWindow::Clock::time_point::max());
    }());
    SUCCEED();
}
