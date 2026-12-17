#include <atomic>
#include <chrono>
#include <future>
#include <memory>
#include <optional>
#include <thread>

#include <catch2/catch_test_macros.hpp>

#include "../support/manual_steady_clock.hpp"
#include "host/stop_deadline.hpp"

using namespace std::chrono_literals;
using qvn::host::StopDeadline;
using qvn::testing::ManualSteadyClock;

namespace {

/// @brief Moves the clock and waits for the watchdog to look at it again.
/// @param clock The clock.
/// @param by How far it moves.
/// @return `true` when the watchdog looked again; otherwise `false`.
bool step(ManualSteadyClock& clock, std::chrono::milliseconds by)
{
    const auto before = clock.pauses();
    clock.advance(by);
    return clock.until_paused(before + 1);
}

} // namespace

TEST_CASE("A teardown that outlasts its grace is declared expired, once, and not before the stop", "[host][deadline]")
{
    ManualSteadyClock clock;
    std::atomic_bool stopping = false;
    std::atomic_int calls = 0;
    std::promise<ManualSteadyClock::time_point> expired_at;
    auto expired = expired_at.get_future();
    constexpr auto grace = 200ms;
    ManualSteadyClock::time_point stopped;
    {
        const StopDeadline deadline([&stopping] { return stopping.load(); },
            [&] { if (calls++ == 0) { expired_at.set_value(clock.now()); } }, grace, clock);
        REQUIRE(clock.until_paused(1));
        REQUIRE(step(clock, 1h));
        CHECK(expired.wait_for(0ms) == std::future_status::timeout);
        stopped = clock.now();
        stopping = true;
        REQUIRE(step(clock, 50ms));
        CHECK(expired.wait_for(0ms) == std::future_status::timeout);
        REQUIRE(step(clock, 199ms));
        CHECK(expired.wait_for(0ms) == std::future_status::timeout);
        clock.advance(1ms);
        REQUIRE(expired.wait_for(10s) == std::future_status::ready);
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

TEST_CASE("A deadline that is destroyed before any stop never expires, however far the clock goes", "[host][deadline]")
{
    ManualSteadyClock clock;
    std::atomic_int calls = 0;
    {
        const StopDeadline deadline([] { return false; }, [&] { ++calls; }, 0ms, clock);
        REQUIRE(clock.until_paused(1));
        REQUIRE(step(clock, 24h));
        REQUIRE(step(clock, 24h));
        CHECK(calls == 0);
    }
    CHECK(calls == 0);
}

TEST_CASE("A teardown that ends within its grace cancels the deadline at once", "[host][deadline]")
{
    ManualSteadyClock clock;
    std::atomic_int calls = 0;
    std::optional<StopDeadline> deadline;
    deadline.emplace([] { return true; }, [&] { ++calls; }, 60s, clock);
    REQUIRE(clock.until_paused(1));
    std::promise<void> destroyed;
    auto done = destroyed.get_future();
    const std::jthread destroyer([&] {
        deadline.reset();
        destroyed.set_value();
    });
    CHECK(done.wait_for(10s) == std::future_status::ready);
    CHECK(calls == 0);
}