#include <atomic>
#include <cstddef>
#include <optional>
#include <thread>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "delivery/seat_limit.hpp"

using qvn::delivery::SeatLimit;

TEST_CASE("A limit gives as many seats as it was made with and refuses the next", "[delivery][seats]")
{
    SeatLimit limit(2);

    const auto first = limit.take();
    const auto second = limit.take();
    const auto third = limit.take();

    CHECK(first.has_value());
    CHECK(second.has_value());
    CHECK_FALSE(third.has_value());
    CHECK(limit.taken() == 2);
}

TEST_CASE("A limit of no seat refuses every request", "[delivery][seats]")
{
    SeatLimit limit(0);

    CHECK_FALSE(limit.take().has_value());
    CHECK(limit.taken() == 0);
}

TEST_CASE("A seat is given back when it is destroyed and the place can be taken again", "[delivery][seats]")
{
    SeatLimit limit(1);
    {
        const auto held = limit.take();
        REQUIRE(held.has_value());
        CHECK(limit.taken() == 1);
        CHECK_FALSE(limit.take().has_value());
    }

    CHECK(limit.taken() == 0);
    CHECK(limit.take().has_value());
}

TEST_CASE("A seat that is moved keeps its one place and the seat it left gives none back", "[delivery][seats]")
{
    SeatLimit limit(2);
    auto first = limit.take();
    REQUIRE(first.has_value());
    {
        const auto moved = std::move(first);
        CHECK(limit.taken() == 1);

        first.reset();

        CHECK(limit.taken() == 1);
    }

    CHECK(limit.taken() == 0);
}

TEST_CASE("Seats taken from several threads never pass the limit and all come back", "[delivery][seats]")
{
    constexpr std::size_t seats = 3;
    SeatLimit limit(seats);
    std::atomic<std::size_t> inside{0};
    std::atomic<std::size_t> most{0};
    {
        constexpr int workers = 8;
        std::vector<std::jthread> threads;
        threads.reserve(workers);
        for (int id = 0; id < workers; ++id) {
            threads.emplace_back([&] {
                for (int round = 0; round < 2000; ++round) {
                    const auto seat = limit.take();
                    if (!seat.has_value()) { continue; }
                    const auto now = ++inside;
                    auto seen = most.load();
                    while (now > seen && !most.compare_exchange_weak(seen, now)) { std::this_thread::yield(); }
                    --inside;
                }
            });
        }
    }

    CHECK(most.load() >= 1);
    CHECK(most.load() <= seats);
    CHECK(limit.taken() == 0);
}
