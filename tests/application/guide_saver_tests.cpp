#include <atomic>
#include <chrono>
#include <mutex>
#include <stdexcept>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "../support/manual_steady_clock.hpp"
#include "../support/precondition_trap.hpp"
#include "../support/recording_diagnostics.hpp"
#include "../support/recording_telemetry.hpp"
#include "application/guide_saver.hpp"

using namespace qvn::application;
using namespace std::chrono_literals;
using qvn::domain::ServiceId;
using qvn::testing::ManualSteadyClock;
using qvn::testing::RecordingDiagnostics;

namespace {

/// @brief The instant the clock gives.
constexpr std::chrono::sys_seconds noon = std::chrono::sys_days(std::chrono::year(2026) / 12 / 7) + 12h;

/// @brief Makes an event.
/// @param id The event identifier.
/// @return The event.
GuideEvent event(std::uint16_t id)
{
    return GuideEvent{8572, 203, ServiceId(1), id, noon + 1h, 1h, "t", ""};
}

/// @brief Gives a fixed instant, or fails as a clock that could not be read would.
class FixedWallClock final : public WallClock {
public:
    /// @inheritdoc
    [[nodiscard]] std::chrono::sys_seconds now() const override
    {
        if (failing) { throw std::runtime_error("clock"); }
        return noon;
    }

    /// @brief Whether reading the clock fails.
    std::atomic<bool> failing = false;
};

/// @brief Counts the snapshots, which come from the thread of the saver.
class CountingPersistence final : public GuidePersistence {
public:
    /// @inheritdoc
    std::vector<GuideEvent> load() noexcept override { return {}; }

    /// @inheritdoc
    std::expected<void, GuideSaveFailure> save(std::span<const GuideEvent> events, std::chrono::sys_seconds) noexcept override
    {
        ++saves;
        held = events.size();
        return {};
    }
    /// @brief The snapshots taken.
    std::atomic<unsigned> saves = 0;
    /// @brief The events the last snapshot held.
    std::atomic<std::size_t> held = 0;
};

/// @brief What a case needs to run a saver.
struct Fixture {
    /// @brief Takes the counts of the store.
    qvn::testing::RecordingTelemetry telemetry;
    /// @brief The store of the guide.
    GuideStore store{64, telemetry};
    /// @brief Counts the snapshots.
    CountingPersistence persistence;
    /// @brief The wall clock of the case.
    FixedWallClock wall;
    /// @brief Takes the lines of the saver.
    RecordingDiagnostics diagnostics;
    /// @brief The checkpoint the saver saves through.
    GuideCheckpoint checkpoint{store, persistence, wall, diagnostics};
    /// @brief The clock the interval is measured on.
    ManualSteadyClock clock;

    /// @brief Stores an event.
    /// @param id The event identifier.
    void put(std::uint16_t id) { REQUIRE(store.put(event(id), noon) == GuidePutResult::stored); }
};

} // namespace

TEST_CASE("The guide is saved when the saver starts, with no wait for the interval", "[application][guide][saver]")
{
    Fixture fixture;
    fixture.put(1);

    const GuideSaver saver(fixture.checkpoint, fixture.clock, fixture.diagnostics, 60s);

    REQUIRE(fixture.clock.until_paused(1));
    CHECK(fixture.persistence.saves == 1);
    CHECK(fixture.persistence.held == 1);
}

TEST_CASE("A new event waits for the interval, which the clock measures and no real time does", "[application][guide][saver]")
{
    Fixture fixture;
    fixture.put(1);
    const GuideSaver saver(fixture.checkpoint, fixture.clock, fixture.diagnostics, 60s);
    REQUIRE(fixture.clock.until_paused(1));
    fixture.put(2);

    fixture.clock.advance(59s);
    REQUIRE(fixture.clock.until_paused(2));
    CHECK(fixture.persistence.saves == 1);

    fixture.clock.advance(1s);
    REQUIRE(fixture.clock.until_paused(3));
    CHECK(fixture.persistence.saves == 2);
    CHECK(fixture.persistence.held == 2);
}

TEST_CASE("An interval with nothing new writes nothing", "[application][guide][saver]")
{
    Fixture fixture;
    fixture.put(1);
    const GuideSaver saver(fixture.checkpoint, fixture.clock, fixture.diagnostics, 60s);
    REQUIRE(fixture.clock.until_paused(1));

    fixture.clock.advance(60s);
    REQUIRE(fixture.clock.until_paused(2));

    CHECK(fixture.persistence.saves == 1);
    CHECK(fixture.diagnostics.count(DiagnosticLevel::debug, "guide.checkpoint_unchanged") == 1);
}

TEST_CASE("Stopping the saver saves what arrived since the last snapshot", "[application][guide][saver]")
{
    Fixture fixture;
    fixture.put(1);
    {
        const GuideSaver saver(fixture.checkpoint, fixture.clock, fixture.diagnostics, 60s);
        REQUIRE(fixture.clock.until_paused(1));
        fixture.put(2);
        fixture.put(3);
    }

    CHECK(fixture.persistence.saves == 2);
    CHECK(fixture.persistence.held == 3);
}

TEST_CASE("A saver stopped at once ends without waiting for the interval and has written the guide once", "[application][guide][saver]")
{
    Fixture fixture;
    { const GuideSaver saver(fixture.checkpoint, fixture.clock, fixture.diagnostics, 1h); }

    CHECK(fixture.persistence.saves == 1);
}

TEST_CASE("An interval of zero is a violated precondition", "[application][guide][saver][precondition]")
{
    const qvn::testing::PreconditionTrap trap;
    Fixture fixture;

    CHECK_THROWS_AS(GuideSaver(fixture.checkpoint, fixture.clock, fixture.diagnostics, 0ms), qvn::testing::PreconditionViolation);
}

TEST_CASE("A save that faults is written and the saver goes on with the next one", "[application][guide][saver]")
{
    Fixture fixture;
    fixture.put(1);
    fixture.wall.failing = true;
    const GuideSaver saver(fixture.checkpoint, fixture.clock, fixture.diagnostics, 60s);
    REQUIRE(fixture.clock.until_paused(1));
    CHECK(fixture.diagnostics.count(DiagnosticLevel::error, "guide.saver_fault") == 1);
    CHECK(fixture.persistence.saves == 0);

    fixture.wall.failing = false;
    fixture.clock.advance(60s);
    REQUIRE(fixture.clock.until_paused(2));

    CHECK(fixture.persistence.saves == 1);
}