#include <chrono>
#include <utility>

#include <catch2/catch_test_macros.hpp>

#include "application/wall_clock.hpp"

using namespace qvn::application;
using namespace std::chrono_literals;

namespace {

/// @brief The instant the cases start from.
const std::chrono::sys_seconds fixed = std::chrono::sys_days(std::chrono::year(2026) / 12 / 7) + 12h;

/// @brief Reads a clock through the port, as a component holding a reference does.
std::chrono::sys_seconds read(const WallClock& clock)
{
    return clock.now();
}

} // namespace

static_assert(InstantSource<decltype([] { return fixed; })>);
static_assert(!InstantSource<int>);
static_assert(!InstantSource<decltype([](int) { return fixed; })>);
static_assert(!InstantSource<decltype([] { return 3; })>);
static_assert(!InstantSource<decltype([] { return std::chrono::sys_time<std::chrono::milliseconds>{}; })>);

TEST_CASE("A callable clock answers what its callable gives, and a change of the captured state is seen", "[application][clock]")
{
    std::chrono::sys_seconds instant = fixed;
    const CallableWallClock clock([&instant] { return instant; });

    CHECK(read(clock) == fixed);
    instant += 90s;
    CHECK(read(clock) == fixed + 90s);
}

TEST_CASE("The clock of the system is a whole second near the present", "[application][clock]")
{
    const SystemWallClock clock;
    const auto before = std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now());

    const auto first = clock.now();
    const auto after = std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now());

    CHECK(first >= before);
    CHECK(first <= after);
}

TEST_CASE("A callable clock may be moved with its callable", "[application][clock]")
{
    CallableWallClock original([captured = fixed] { return captured; });
    const CallableWallClock moved(std::move(original));

    CHECK(moved.now() == fixed);
}
