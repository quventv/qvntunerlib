#include <atomic>
#include <chrono>
#include <cstddef>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "../support/eventually.hpp"
#include "manual_steady_clock.hpp"
#include "session/scan_pause.hpp"

using namespace std::chrono_literals;
using qvn::session::ScanPause;
using qvn::testing::eventually;
using qvn::testing::ManualSteadyClock;

namespace {

/// @brief Waits until a pause holds a given number of waits that have read their start, for at most five seconds.
void await_waiting(const ScanPause& pause, std::size_t count)
{
    static_cast<void>(eventually([&] { return pause.waiting() >= count; }));
}

/// @brief Runs a wait on a thread and tells whether it has ended.
/// @details The constructor returns once the wait has read its start from the clock, so a case that moves the clock afterwards
/// moves it against a start that is already fixed. The destructor wakes the pause, so a case that fails cannot hang in the join.
class Waiter final {
public:
    /// @brief Starts the wait and returns once it has read its start.
    /// @param pause The pause.
    explicit Waiter(ScanPause& pause) : pause_(pause), before_(pause.waiting()), thread_([this, &pause] {
        pause.wait();
        ended_ = true;
    })
    {
        await_waiting(pause, before_ + 1);
    }

    /// @brief Wakes the pause.
    ~Waiter() { pause_.wake(); }
    Waiter(const Waiter&) = delete;
    Waiter& operator=(const Waiter&) = delete;

    /// @brief Tells whether the wait ended.
    /// @return `true` when it did; otherwise `false`.
    [[nodiscard]] bool ended() const { return ended_.load(); }

private:
    /// @brief The pause.
    ScanPause& pause_;
    /// @brief How many waits there were before this one.
    std::size_t before_;
    /// @brief Whether the wait ended.
    std::atomic<bool> ended_{false};
    /// @brief The thread that waits.
    std::jthread thread_;
};

} // namespace

TEST_CASE("A wait ends when the clock has moved the whole length, and not before", "[session][pause]")
{
    ManualSteadyClock clock;
    ScanPause pause(4s, clock);
    Waiter waiter(pause);

    clock.advance(3999ms);
    REQUIRE(clock.until_paused(2));
    CHECK_FALSE(waiter.ended());

    clock.advance(1ms);
    CHECK(eventually([&] { return waiter.ended(); }));
    CHECK(pause.waiting() == 0);
}

TEST_CASE("A wake ends the wait at once, however far the clock is from its end", "[session][pause]")
{
    ManualSteadyClock clock;
    ScanPause pause(1h, clock);
    Waiter waiter(pause);
    REQUIRE(clock.until_paused(1));
    REQUIRE_FALSE(waiter.ended());

    pause.wake();

    CHECK(eventually([&] { return waiter.ended(); }));
}

TEST_CASE("A wake that came before the wait began does not end it", "[session][pause]")
{
    ManualSteadyClock clock;
    ScanPause pause(4s, clock);
    pause.wake();
    Waiter waiter(pause);

    REQUIRE(clock.until_paused(1));
    CHECK_FALSE(waiter.ended());
    clock.advance(4s);
    CHECK(eventually([&] { return waiter.ended(); }));
}

TEST_CASE("A pause that was closed ends the waits under way and the waits to come at once", "[session][pause]")
{
    ManualSteadyClock clock;
    ScanPause pause(1h, clock);
    Waiter under_way(pause);
    REQUIRE(clock.until_paused(1));

    pause.close();
    std::atomic<bool> to_come_ended{false};
    const std::jthread to_come([&] {
        pause.wait();
        to_come_ended = true;
    });

    CHECK(eventually([&] { return under_way.ended(); }));
    CHECK(eventually([&] { return to_come_ended.load(); }));
    CHECK(pause.waiting() == 0);
}

TEST_CASE("One wake ends every wait under way", "[session][pause]")
{
    ManualSteadyClock clock;
    ScanPause pause(1h, clock);
    Waiter first(pause);
    Waiter second(pause);
    Waiter third(pause);

    pause.wake();

    CHECK(eventually([&] { return first.ended() && second.ended() && third.ended(); }));
}

TEST_CASE("A pause of zero length ends at once and a pause called as a function waits as wait does", "[session][pause]")
{
    ManualSteadyClock clock;
    ScanPause none(0ms, clock);
    ScanPause four(4s, clock);

    none();
    std::atomic<bool> ended{false};
    const std::jthread caller([&] {
        four();
        ended = true;
    });
    await_waiting(four, 1);
    CHECK_FALSE(ended.load());

    four.wake();

    CHECK(eventually([&] { return ended.load(); }));
    CHECK(four.waiting() == 0);
}
