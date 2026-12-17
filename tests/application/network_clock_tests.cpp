#include <chrono>
#include <string>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "../support/present.hpp"
#include "../support/recording_diagnostics.hpp"
#include "application/network_clock.hpp"

using namespace qvn::application;
using namespace std::chrono_literals;
using qvn::testing::RecordingDiagnostics;

namespace {

/// @brief The instant the cases start at.
constexpr std::chrono::sys_seconds noon = std::chrono::sys_days(std::chrono::year(2026) / 12 / 7) + 12h;

/// @brief Tells the instant a case sets.
class ManualClock final : public WallClock {
public:
    /// @inheritdoc
    [[nodiscard]] std::chrono::sys_seconds now() const override { return at; }

    /// @brief The instant the clock gives.
    std::chrono::sys_seconds at = noon;
};

/// @brief Holds a clock under test with the fixtures it reads and writes through.
struct Rig {
    /// @brief The local clock.
    ManualClock wall;
    /// @brief Takes the lines of the clock.
    RecordingDiagnostics diagnostics;
    /// @brief The clock under test.
    NetworkClock clock{wall, diagnostics};

    /// @brief Observes an instant that stands the given distance from the local one.
    /// @param skew The broadcast time minus the local time.
    void observe(std::chrono::seconds skew) { clock.observe(wall.at + skew); }
};

} // namespace

TEST_CASE("Before a time table is read nothing is known", "[application][clock]")
{
    const Rig rig{};

    CHECK_FALSE(rig.clock.read().has_value());
    CHECK(rig.diagnostics.lines().empty());
}

TEST_CASE("A local clock within the tolerance is known and is not warned about", "[application][clock]")
{
    Rig rig;

    rig.observe(90s);

    const auto reading = rig.clock.read();
    REQUIRE(reading);
    CHECK(qvn::testing::present(reading).skew == 90s);
    CHECK(qvn::testing::present(reading).observed == noon);
    CHECK_FALSE(qvn::testing::present(reading).suspect());
    CHECK(rig.diagnostics.count(DiagnosticLevel::warning) == 0);
}

TEST_CASE("The tolerance is inclusive and the second past it is wrong, on either side", "[application][clock]")
{
    Rig rig;

    rig.observe(ClockReading::tolerance);
    CHECK_FALSE(qvn::testing::present(rig.clock.read()).suspect());
    rig.observe(-ClockReading::tolerance);
    CHECK_FALSE(qvn::testing::present(rig.clock.read()).suspect());
    rig.observe(ClockReading::tolerance + 1s);
    CHECK(qvn::testing::present(rig.clock.read()).suspect());
    rig.observe(0s);
    rig.observe(-ClockReading::tolerance - 1s);
    CHECK(qvn::testing::present(rig.clock.read()).suspect());
}

TEST_CASE("A clock that turns wrong is warned about once, and again only after it has been right", "[application][clock]")
{
    Rig rig;

    rig.observe(3h);
    rig.wall.at = noon + 30s;
    rig.observe(3h);
    rig.wall.at = noon + 60s;
    rig.observe(3h);
    const auto once = rig.diagnostics.count(DiagnosticLevel::warning, "clock.skew");
    rig.wall.at = noon + 90s;
    rig.observe(90s);
    rig.wall.at = noon + 120s;
    rig.observe(4h);

    CHECK(once == 1);
    CHECK(rig.diagnostics.count(DiagnosticLevel::warning, "clock.skew") == 2);
}

TEST_CASE("A clock that is wrong at the first reading is warned about at once", "[application][clock]")
{
    Rig rig;

    rig.observe(-5h);

    CHECK(rig.diagnostics.count(DiagnosticLevel::warning, "clock.skew") == 1);
    CHECK(rig.diagnostics.count(DiagnosticLevel::info, "clock.first") == 1);
    CHECK(rig.diagnostics.count(DiagnosticLevel::info, "clock.right") == 0);
}

TEST_CASE("A clock that returns to the right is told once, with the tolerance it came within", "[application][clock]")
{
    Rig rig;
    rig.observe(2h);

    rig.observe(5s);
    rig.observe(6s);

    CHECK(rig.diagnostics.count(DiagnosticLevel::info, "clock.right") == 1);
    CHECK(rig.diagnostics.last_message("clock.right").find("120") != std::string::npos);
}

TEST_CASE("The first comparison is told once and every comparison leaves a trace", "[application][clock]")
{
    Rig rig;

    rig.observe(1s);
    rig.observe(2s);
    rig.observe(3s);

    CHECK(rig.diagnostics.count(DiagnosticLevel::info, "clock.first") == 1);
    CHECK(rig.diagnostics.count(DiagnosticLevel::trace, "clock.compared") == 3);
}

TEST_CASE("The last observation is the one that stands", "[application][clock]")
{
    Rig rig;

    rig.observe(5s);
    rig.wall.at = noon + 40s;
    rig.observe(7s);

    const auto reading = rig.clock.read();
    REQUIRE(reading);
    CHECK(qvn::testing::present(reading).skew == 7s);
    CHECK(qvn::testing::present(reading).observed == noon + 40s);
}

TEST_CASE("An instant given through the observer port is compared like any other", "[application][clock]")
{
    Rig rig;
    TimeObserver& observer = rig.clock;

    observer.observe(noon + 4h);

    REQUIRE(rig.clock.read());
    CHECK(qvn::testing::present(rig.clock.read()).suspect());
}

TEST_CASE("The observer that ignores time takes any instant and keeps none", "[application][clock]")
{
    IgnoredTime ignored;
    TimeObserver& observer = ignored;

    CHECK_NOTHROW(observer.observe(noon));
}

TEST_CASE("Observations from several threads leave a whole reading", "[application][clock]")
{
    Rig rig;
    std::vector<std::thread> threads;
    threads.reserve(4);
    for (int each = 0; each < 4; ++each) {
        threads.emplace_back([&rig, each] {
            for (int at = 0; at < 200; ++at) { rig.clock.observe(noon + std::chrono::seconds(each)); }
        });
    }
    for (auto& thread : threads) { thread.join(); }

    const auto reading = rig.clock.read();

    REQUIRE(reading);
    CHECK(qvn::testing::present(reading).skew >= 0s);
    CHECK(qvn::testing::present(reading).skew <= 3s);
    CHECK(qvn::testing::present(reading).observed == noon);
    CHECK(rig.diagnostics.count(DiagnosticLevel::info, "clock.first") == 1);
    CHECK(rig.diagnostics.count(DiagnosticLevel::trace, "clock.compared") == 800);
}
