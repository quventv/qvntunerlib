#include <atomic>
#include <chrono>
#include <future>
#include <thread>

#include <catch2/catch_test_macros.hpp>

#include "host/stop_deadline.hpp"

using namespace std::chrono_literals;
using qvn::host::StopDeadline;
using Clock = std::chrono::steady_clock;

TEST_CASE("A teardown that outlasts its grace is declared expired, once, and not before the stop", "[host][deadline]")
{
    std::atomic_bool stopping = false;
    std::atomic_int calls = 0;
    std::promise<Clock::time_point> expired_at;
    auto expired = expired_at.get_future();
    constexpr auto grace = 200ms;
    Clock::time_point stopped;
    {
        const StopDeadline deadline([&stopping] { return stopping.load(); },
            [&] { if (calls++ == 0) { expired_at.set_value(Clock::now()); } }, grace);
        CHECK(expired.wait_for(300ms) == std::future_status::timeout);
        stopped = Clock::now();
        stopping = true;
        REQUIRE(expired.wait_for(10s) == std::future_status::ready);
        std::this_thread::sleep_for(200ms);
    }
    CHECK(expired.get() - stopped >= grace);
    CHECK(calls == 1);
}

TEST_CASE("A deadline with no grace expires as soon as the stop is seen", "[host][deadline]")
{
    std::atomic_int calls = 0;
    std::promise<void> expired_at;
    auto expired = expired_at.get_future();
    const StopDeadline deadline([] { return true; }, [&] { if (calls++ == 0) { expired_at.set_value(); } }, 0ms);
    CHECK(expired.wait_for(10s) == std::future_status::ready);
}

TEST_CASE("A deadline that is destroyed before any stop never expires", "[host][deadline]")
{
    std::atomic_int calls = 0;
    {
        const StopDeadline deadline([] { return false; }, [&] { ++calls; }, 0ms);
        std::this_thread::sleep_for(200ms);
    }
    CHECK(calls == 0);
}

TEST_CASE("A teardown that ends within its grace cancels the deadline at once", "[host][deadline]")
{
    std::atomic_int calls = 0;
    const auto begun = Clock::now();
    {
        const StopDeadline deadline([] { return true; }, [&] { ++calls; }, 60s);
        std::this_thread::sleep_for(150ms);
    }
    CHECK(Clock::now() - begun < 10s);
    CHECK(calls == 0);
}
