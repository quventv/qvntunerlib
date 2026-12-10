#include <atomic>
#include <catch2/catch_test_macros.hpp>
#include <thread>
#include <vector>

#include "delivery/seat_limit.hpp"

using qvn::delivery::SeatLimit;

TEST_CASE("Seats are given up to the limit and no further", "[delivery][seats]")
{
    SeatLimit limit(2);

    auto first = limit.take();
    auto second = limit.take();
    const auto third = limit.take();

    CHECK(first.has_value());
    CHECK(second.has_value());
    CHECK_FALSE(third.has_value());
    CHECK(limit.taken() == 2);
}

TEST_CASE("A seat comes back when its holder is destroyed", "[delivery][seats]")
{
    SeatLimit limit(1);
    {
        const auto seat = limit.take();
        REQUIRE(seat.has_value());
        CHECK_FALSE(limit.take().has_value());
    }

    CHECK(limit.taken() == 0);
    CHECK(limit.take().has_value());
}

TEST_CASE("A moved seat is given back once", "[delivery][seats]")
{
    SeatLimit limit(1);
    auto first = limit.take();
    REQUIRE(first.has_value());

    {
        std::optional<SeatLimit::Seat> moved(std::move(first));
        CHECK(limit.taken() == 1);
    }

    CHECK(limit.taken() == 0);
}

TEST_CASE("A limit of zero gives no seat", "[delivery][seats]")
{
    SeatLimit limit(0);

    CHECK_FALSE(limit.take().has_value());
    CHECK(limit.taken() == 0);
}

TEST_CASE("Many threads taking and giving back seats never hold more than the limit", "[delivery][seats]")
{
    SeatLimit limit(3);
    std::atomic<bool> over{false};
    std::vector<std::thread> threads;
    for (int each = 0; each < 6; ++each) {
        threads.emplace_back([&] {
            for (int round = 0; round < 2000; ++round) {
                const auto seat = limit.take();
                if (limit.taken() > 3) { over = true; }
            }
        });
    }

    for (auto& thread : threads) { thread.join(); }

    CHECK_FALSE(over.load());
    CHECK(limit.taken() == 0);
}