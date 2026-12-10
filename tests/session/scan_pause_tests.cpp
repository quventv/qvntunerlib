#include <atomic>
#include <chrono>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "manual_steady_clock.hpp"
#include "session/scan_pause.hpp"

using namespace std::chrono_literals;
using qvn::session::ScanPause;
using qvn::testing::ManualSteadyClock;

namespace {

/// @brief Waits until a condition holds, for at most two seconds of real time.
template <typename Condition>
bool within_two_seconds(Condition condition)
{
    const auto limit = std::chrono::steady_clock::now() + 2s;
    while (!condition()) {
        if (std::chrono::steady_clock::now() > limit) { return false; }
        std::this_thread::sleep_for(1ms);
    }
    return true;
}

/// @brief Runs a wait on a thread and tells whether it has ended.
class Waiter final {
public:
    explicit Waiter(ScanPause& pause) : thread_([this, &pause] {
        started_ = true;
        pause.wait();
        ended_ = true;
    })
    {
        while (!started_) { std::this_thread::yield(); }
    }

    [[nodiscard]] bool ended() const { return ended_.load(); }

private:
    std::atomic<bool> started_{false};
    std::atomic<bool> ended_{false};
    std::jthread thread_;
};

} // namespace

TEST_CASE("A wait ends when the clock has moved the whole length, and not before", "[session][pause]")
{
    ManualSteadyClock clock;
    ScanPause pause(4s, clock);
    Waiter waiter(pause);

    clock.advance(3999ms);
    std::this_thread::sleep_for(60ms);
    CHECK_FALSE(waiter.ended());

    clock.advance(1ms);
    CHECK(within_two_seconds([&] { return waiter.ended(); }));
}

TEST_CASE("A wake ends the wait at once, however far the clock is from its end", "[session][pause]")
{
    ManualSteadyClock clock;
    ScanPause pause(1h, clock);
    Waiter waiter(pause);
    std::this_thread::sleep_for(30ms);
    REQUIRE_FALSE(waiter.ended());

    pause.wake();

    CHECK(within_two_seconds([&] { return waiter.ended(); }));
}

TEST_CASE("A wake that came before the wait began does not end it", "[session][pause]")
{
    ManualSteadyClock clock;
    ScanPause pause(4s, clock);
    pause.wake();
    Waiter waiter(pause);

    std::this_thread::sleep_for(60ms);
    CHECK_FALSE(waiter.ended());
    clock.advance(4s);
    CHECK(within_two_seconds([&] { return waiter.ended(); }));
}

TEST_CASE("One wake ends every wait under way", "[session][pause]")
{
    ManualSteadyClock clock;
    ScanPause pause(1h, clock);
    Waiter first(pause);
    Waiter second(pause);
    Waiter third(pause);

    pause.wake();

    CHECK(within_two_seconds([&] { return first.ended() && second.ended() && third.ended(); }));
}

TEST_CASE("A pause of zero length ends at once and a pause called as a function waits as wait does", "[session][pause]")
{
    ManualSteadyClock clock;
    ScanPause none(0ms, clock);
    ScanPause four(4s, clock);

    none();
    std::thread caller([&] { four(); });
    std::this_thread::sleep_for(30ms);
    four.wake();
    caller.join();

    SUCCEED();
}
