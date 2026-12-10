#include <atomic>
#include <stop_token>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <thread>
#include <vector>

#include "../support/manual_steady_clock.hpp"
#include "application/steady_clock.hpp"

using namespace std::chrono_literals;
using qvn::application::SteadyClock;
using qvn::application::SystemSteadyClock;
using qvn::testing::ManualSteadyClock;

TEST_CASE("The system clock never goes back and stays within a second of the standard monotonic clock", "[clock][steady]")
{
    const SystemSteadyClock clock;
    const SteadyClock& port = clock;

    const auto before = std::chrono::steady_clock::now();
    const auto first = port.now();
    const auto second = port.now();
    const auto after = std::chrono::steady_clock::now();

    CHECK(first >= before);
    CHECK(second >= first);
    CHECK(second <= after);
    CHECK(after - before < 1s);
}

TEST_CASE("The manual clock stays where it is until it is moved and then moves exactly as far", "[clock][steady]")
{
    ManualSteadyClock clock;
    const auto start = clock.now();

    CHECK(clock.now() == start);
    clock.advance(250ms);
    CHECK(clock.now() - start == 250ms);
    clock.advance(0ms);
    CHECK(clock.now() - start == 250ms);
}

TEST_CASE("The manual clock never goes back", "[clock][steady]")
{
    ManualSteadyClock clock;
    clock.advance(100ms);
    const auto reached = clock.now();

    clock.advance(-50ms);

    CHECK(clock.now() == reached);
}

TEST_CASE("The manual clock starts at the instant it is given", "[clock][steady]")
{
    const ManualSteadyClock clock(SteadyClock::time_point(5s));

    CHECK(clock.now() == SteadyClock::time_point(5s));
}

TEST_CASE("Readers of the manual clock never see it go back while another thread moves it", "[clock][steady]")
{
    ManualSteadyClock clock;
    std::atomic<bool> stop{false};
    std::atomic<bool> went_back{false};
    std::vector<std::thread> readers;
    readers.reserve(3);
    for (int each = 0; each < 3; ++each) {
        readers.emplace_back([&] {
            auto last = clock.now();
            while (!stop.load()) {
                const auto now = clock.now();
                if (now < last) { went_back = true; }
                last = now;
            }
        });
    }

    for (int step = 0; step < 2000; ++step) { clock.advance(1ms); }
    stop = true;
    for (auto& reader : readers) { reader.join(); }

    CHECK_FALSE(went_back.load());
}
TEST_CASE("The system clock pauses for about the step and ends the pause at once on a stop", "[clock][steady]")
{
    const SystemSteadyClock clock;
    const auto before = std::chrono::steady_clock::now();

    clock.pause(clock.now(), 30ms, {});

    CHECK(std::chrono::steady_clock::now() - before >= 25ms);
    std::jthread waiter([&](const std::stop_token& stop) { clock.pause(clock.now(), 1h, stop); });
    waiter.request_stop();
    waiter.join();
}

TEST_CASE("The manual clock pauses a caller until it is moved past the instant the caller saw", "[clock][steady]")
{
    ManualSteadyClock clock;
    const auto seen = clock.now();
    std::atomic<bool> woke{false};
    std::thread waiter([&] {
        clock.pause(seen, 1ms, {});
        woke = true;
    });
    REQUIRE(clock.until_paused(1));

    CHECK_FALSE(woke.load());
    clock.advance(1ms);
    waiter.join();

    CHECK(woke.load());
}

TEST_CASE("The manual clock does not pause a caller that saw an instant the clock has passed", "[clock][steady]")
{
    ManualSteadyClock clock;
    const auto seen = clock.now();
    clock.advance(1ms);

    clock.pause(seen, 1h, {});

    CHECK(clock.until_paused(1, 0ms));
}

TEST_CASE("A stop ends a pause on the manual clock that is never moved", "[clock][steady]")
{
    ManualSteadyClock clock;
    const auto seen = clock.now();
    std::jthread waiter([&](const std::stop_token& stop) { clock.pause(seen, 1h, stop); });
    REQUIRE(clock.until_paused(1));

    waiter.request_stop();
    waiter.join();

    CHECK(clock.now() == seen);
}