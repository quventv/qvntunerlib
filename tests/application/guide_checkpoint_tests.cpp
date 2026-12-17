#include <chrono>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "../support/recording_diagnostics.hpp"
#include "../support/recording_telemetry.hpp"
#include "application/guide_checkpoint.hpp"

using namespace qvn::application;
using namespace std::chrono_literals;
using qvn::domain::ServiceId;
using qvn::testing::RecordingDiagnostics;

namespace {

/// @brief The instant the cases are set at.
constexpr std::chrono::sys_seconds now = std::chrono::sys_days(std::chrono::year(2026) / 12 / 7) + 12h;

/// @brief Makes an event.
/// @param id The event identifier.
/// @param starts The start.
/// @param lasts The length.
/// @param title The title.
/// @return The event.
GuideEvent event(std::uint16_t id, std::chrono::sys_seconds starts, std::chrono::seconds lasts, std::string title = "t")
{
    return GuideEvent{8572, 203, ServiceId(1), id, starts, lasts, std::move(title), ""};
}

/// @brief Gives the instant a case sets.
class SetClock final : public WallClock {
public:
    /// @inheritdoc
    [[nodiscard]] std::chrono::sys_seconds now() const override { return instant; }

    /// @brief The instant the clock gives.
    std::chrono::sys_seconds instant = ::now;
};

/// @brief Keeps what it is given and answers what it was told to.
class MemoryPersistence final : public GuidePersistence {
public:
    /// @inheritdoc
    std::vector<GuideEvent> load() noexcept override { ++loads; return loaded; }

    /// @inheritdoc
    std::expected<void, GuideSaveFailure> save(std::span<const GuideEvent> events, std::chrono::sys_seconds saved) noexcept override
    {
        ++saves;
        if (refusal) { return std::unexpected(*refusal); }
        written.assign(events.begin(), events.end());
        saved_at = saved;
        return {};
    }

    /// @brief What `load` gives.
    std::vector<GuideEvent> loaded;
    /// @brief What `save` last took.
    std::vector<GuideEvent> written;
    /// @brief The instant `save` was last given.
    std::chrono::sys_seconds saved_at{};
    /// @brief The refusal `save` answers with, or none.
    std::optional<GuideSaveFailure> refusal;
    /// @brief The loads made.
    unsigned loads = 0;
    /// @brief The saves made.
    unsigned saves = 0;
};

/// @brief What a case needs: the store, the persistence, the clock and the checkpoint.
struct Fixture {
    /// @brief Takes the counts of the store.
    qvn::testing::RecordingTelemetry telemetry;
    /// @brief The store of the guide.
    GuideStore store{64, telemetry};
    /// @brief Keeps the snapshot.
    MemoryPersistence persistence;
    /// @brief The clock of the case.
    SetClock clock;
    /// @brief Takes the lines of the checkpoint.
    RecordingDiagnostics diagnostics;
    /// @brief The checkpoint under test.
    GuideCheckpoint checkpoint{store, persistence, clock, diagnostics};
};

} // namespace

TEST_CASE("A restart gets back the events that have not ended and says how many", "[application][guide][checkpoint]")
{
    Fixture fixture;
    fixture.persistence.loaded = {event(1, now - 1h, 2h, "on"), event(2, now + 1h, 1h, "later"), event(3, now - 3h, 1h, "ended")};

    const auto taken = fixture.checkpoint.restore();

    CHECK(taken == 2);
    CHECK(fixture.store.size() == 2);
    CHECK(fixture.persistence.loads == 1);
    CHECK(fixture.diagnostics.count(DiagnosticLevel::info, "guide.checkpoint_restored") == 1);
    CHECK(fixture.diagnostics.last_message("guide.checkpoint_restored") == "2 of the 3 events of the snapshot were restored; the others had ended or were refused.");
}

TEST_CASE("A snapshot of events that have all ended restores none", "[application][guide][checkpoint]")
{
    Fixture fixture;
    fixture.persistence.loaded = {event(1, now - 5h, 1h), event(2, now - 3h, 1h)};

    CHECK(fixture.checkpoint.restore() == 0);
    CHECK(fixture.store.size() == 0);
}

TEST_CASE("A store with room for one takes one of three and the count is the ones it took", "[application][guide][checkpoint]")
{
    qvn::testing::RecordingTelemetry telemetry;
    GuideStore store(1, telemetry);
    MemoryPersistence persistence;
    const SetClock clock{};
    RecordingDiagnostics diagnostics;
    GuideCheckpoint checkpoint(store, persistence, clock, diagnostics);
    persistence.loaded = {event(1, now, 1h), event(2, now, 1h), event(3, now, 1h)};

    CHECK(checkpoint.restore() == 1);
    CHECK(diagnostics.last_message("guide.checkpoint_restored") == "1 of the 3 events of the snapshot were restored; the others had ended or were refused.");
}

TEST_CASE("An empty snapshot restores nothing and still says so", "[application][guide][checkpoint]")
{
    Fixture fixture;

    CHECK(fixture.checkpoint.restore() == 0);
    CHECK(fixture.diagnostics.last_message("guide.checkpoint_restored").starts_with("0 of the 0"));
}

TEST_CASE("Saving writes what the store holds, without the events that ended", "[application][guide][checkpoint]")
{
    Fixture fixture;
    static_cast<void>(fixture.store.put(event(1, now - 1h, 2h, "on"), now - 2h));
    static_cast<void>(fixture.store.put(event(2, now - 90min, 1h, "ends soon"), now - 2h));

    const auto outcome = fixture.checkpoint.save();

    CHECK(outcome == GuideSaveOutcome::saved);
    REQUIRE(fixture.persistence.written.size() == 1);
    CHECK(fixture.persistence.written[0].title == "on");
    CHECK(fixture.persistence.saved_at == now);
    CHECK(fixture.diagnostics.last_message("guide.checkpoint_saved") == "A snapshot of 1 events was stored.");
}

TEST_CASE("An event that ends at the instant of the save is not written", "[application][guide][checkpoint]")
{
    Fixture fixture;
    static_cast<void>(fixture.store.put(event(1, now - 1h, 1h, "ends now"), now - 2h));
    static_cast<void>(fixture.store.put(event(2, now - 1h, 1h + 1s, "one second left"), now - 2h));

    REQUIRE(fixture.checkpoint.save() == GuideSaveOutcome::saved);

    REQUIRE(fixture.persistence.written.size() == 1);
    CHECK(fixture.persistence.written[0].title == "one second left");
}

TEST_CASE("The instant of a save is the clock at the time of the call, and a clock that jumps back is followed", "[application][guide][checkpoint]")
{
    Fixture fixture;
    static_cast<void>(fixture.store.put(event(1, now, 3h, "long"), now));
    fixture.clock.instant = now + 2h;
    REQUIRE(fixture.checkpoint.save() == GuideSaveOutcome::saved);
    CHECK(fixture.persistence.saved_at == now + 2h);
    static_cast<void>(fixture.store.put(event(2, now, 3h, "longer"), now));

    fixture.clock.instant = now - 1h;
    REQUIRE(fixture.checkpoint.save() == GuideSaveOutcome::saved);

    CHECK(fixture.persistence.saved_at == now - 1h);
    CHECK(fixture.persistence.written.size() == 2);
}

TEST_CASE("Nothing stored since the last write means nothing is written again", "[application][guide][checkpoint]")
{
    Fixture fixture;
    static_cast<void>(fixture.store.put(event(1, now, 1h), now));
    REQUIRE(fixture.checkpoint.save() == GuideSaveOutcome::saved);

    CHECK(fixture.checkpoint.save() == GuideSaveOutcome::unchanged);
    CHECK(fixture.persistence.saves == 1);
    CHECK(fixture.diagnostics.count(DiagnosticLevel::debug, "guide.checkpoint_unchanged") == 1);
    static_cast<void>(fixture.store.put(event(1, now, 2h, "replaced"), now));
    CHECK(fixture.checkpoint.save() == GuideSaveOutcome::saved);
    CHECK(fixture.persistence.saves == 2);
}

TEST_CASE("Right after a restore the snapshot already holds the store", "[application][guide][checkpoint]")
{
    Fixture fixture;
    fixture.persistence.loaded = {event(1, now, 1h)};
    static_cast<void>(fixture.checkpoint.restore());

    CHECK(fixture.checkpoint.save() == GuideSaveOutcome::unchanged);
    static_cast<void>(fixture.store.put(event(2, now, 1h), now));
    CHECK(fixture.checkpoint.save() == GuideSaveOutcome::saved);
    CHECK(fixture.persistence.written.size() == 2);
}

TEST_CASE("A refused write warns with its code, is tried again at the next call and leaves the store unharmed", "[application][guide][checkpoint]")
{
    Fixture fixture;
    static_cast<void>(fixture.store.put(event(1, now, 1h), now));
    fixture.persistence.refusal = GuideSaveFailure::not_written;

    CHECK(fixture.checkpoint.save() == GuideSaveOutcome::refused);
    CHECK(fixture.checkpoint.save() == GuideSaveOutcome::refused);
    fixture.persistence.refusal.reset();
    CHECK(fixture.checkpoint.save() == GuideSaveOutcome::saved);
    CHECK(fixture.store.size() == 1);
    CHECK(fixture.persistence.saves == 3);
    CHECK(fixture.diagnostics.count(DiagnosticLevel::warning, "guide.checkpoint_refused") == 2);
    CHECK(fixture.diagnostics.lines()[0].message == "A snapshot of 1 events was not stored: guide_snapshot.not_written.");
}

TEST_CASE("Every failure to store a snapshot is named in the warning", "[application][guide][checkpoint]")
{
    for (const auto failure : {GuideSaveFailure::not_prepared, GuideSaveFailure::too_large, GuideSaveFailure::not_written, GuideSaveFailure::not_flushed}) {
        Fixture fixture;
        static_cast<void>(fixture.store.put(event(1, now, 1h), now));
        fixture.persistence.refusal = failure;

        CHECK(fixture.checkpoint.save() == GuideSaveOutcome::refused);

        CHECK(fixture.diagnostics.last_message("guide.checkpoint_refused").find(std::string(code_of(failure))) != std::string::npos);
    }
}

TEST_CASE("An empty store before any write is written once, as an empty guide", "[application][guide][checkpoint]")
{
    Fixture fixture;

    CHECK(fixture.checkpoint.save() == GuideSaveOutcome::saved);
    CHECK(fixture.persistence.written.empty());
    CHECK(fixture.checkpoint.save() == GuideSaveOutcome::unchanged);
}

TEST_CASE("Every save outcome and every failure has a code of its own", "[application][guide][checkpoint]")
{
    CHECK(code_of(GuideSaveOutcome::saved) == "saved");
    CHECK(code_of(GuideSaveOutcome::unchanged) == "unchanged");
    CHECK(code_of(GuideSaveOutcome::refused) == "refused");
    CHECK(code_of(GuideSaveFailure::not_prepared) == "guide_snapshot.not_prepared");
    CHECK(code_of(GuideSaveFailure::too_large) == "guide_snapshot.too_large");
    CHECK(code_of(GuideSaveFailure::not_written) == "guide_snapshot.not_written");
    CHECK(code_of(GuideSaveFailure::not_flushed) == "guide_snapshot.not_flushed");
}

TEST_CASE("The store counts the events it takes and replaces, and not the ones it refuses", "[application][guide][checkpoint]")
{
    qvn::testing::RecordingTelemetry telemetry;
    GuideStore store(1, telemetry);
    const auto start = store.revision();

    static_cast<void>(store.put(event(1, now, 1h), now));
    const auto stored = store.revision();
    static_cast<void>(store.put(event(1, now, 2h), now));
    const auto replaced = store.revision();
    static_cast<void>(store.put(event(2, now, 1h), now));
    static_cast<void>(store.put(event(3, now - 5h, 1h), now));

    CHECK(stored == start + 1);
    CHECK(replaced == stored + 1);
    CHECK(store.revision() == replaced);
}
