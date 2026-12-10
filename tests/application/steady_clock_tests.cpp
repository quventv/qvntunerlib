#include <atomic>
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