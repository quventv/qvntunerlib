#include <atomic>
#include <catch2/catch_test_macros.hpp>
#include <stdexcept>
#include <thread>
#include <vector>

#include "delivery/diagnostic_channel.hpp"

using qvn::delivery::DiagnosticChannel;

TEST_CASE("A logging operation runs and nothing is counted lost", "[delivery][diagnostic]")
{
    const DiagnosticChannel channel;
    int ran = 0;

    channel.run([&] { ++ran; });

    CHECK(ran == 1);
    CHECK(channel.dropped() == 0);
}

TEST_CASE("A logging operation that throws is counted and does not escape", "[delivery][diagnostic]")
{
    const DiagnosticChannel channel;
    static_assert(noexcept(channel.run([] {})));

    channel.run([] { throw std::runtime_error("fixture"); });
    channel.run([] { throw 1; });
    channel.run([] {});

    CHECK(channel.dropped() == 2);
}

TEST_CASE("Losses counted from several threads are all counted", "[delivery][diagnostic]")
{
    const DiagnosticChannel channel;
    std::vector<std::jthread> workers;
    workers.reserve(4);
    for (int worker = 0; worker < 4; ++worker) {
        workers.emplace_back([&channel] {
            for (int line = 0; line < 100; ++line) { channel.run([] { throw std::runtime_error("fixture"); }); }
        });
    }
    workers.clear();

    CHECK(channel.dropped() == 400);
}