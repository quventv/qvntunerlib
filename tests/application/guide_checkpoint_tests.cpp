#include <chrono>
#include <stdexcept>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "../support/recording_telemetry.hpp"
#include "application/guide_checkpoint.hpp"

using namespace qvn::application;
using namespace std::chrono_literals;
using qvn::domain::ServiceId;

namespace {

std::chrono::sys_seconds now = std::chrono::sys_days(std::chrono::year(2026) / 12 / 7) + 12h;

GuideEvent event(std::uint16_t id, std::chrono::sys_seconds starts, std::chrono::seconds lasts, std::string title = "t")
{
    return GuideEvent{8572, 203, ServiceId(1), id, starts, lasts, std::move(title), ""};
}

/// @brief Keeps what it is given and answers what it was told to.
class MemoryPersistence final : public GuidePersistence {
public:
    std::vector<GuideEvent> load() noexcept override { ++loads; return loaded; }
    std::expected<void, std::string_view> save(std::span<const GuideEvent> events, std::chrono::sys_seconds saved) noexcept override
    {
        ++saves;
        if (refuse) { return std::unexpected("refused"); }
        written.assign(events.begin(), events.end());
        saved_at = saved;
        return {};
    }

    std::vector<GuideEvent> loaded;
    std::vector<GuideEvent> written;
    std::chrono::sys_seconds saved_at{};
    bool refuse = false;
    unsigned loads = 0;
    unsigned saves = 0;
};

struct Fixture {
    qvn::testing::RecordingTelemetry telemetry;
    GuideStore store{64, telemetry};
    MemoryPersistence persistence;
    GuideCheckpoint checkpoint{store, persistence, [] { return now; }};
};

} // namespace

TEST_CASE("The checkpoint needs a clock", "[application][guide][checkpoint]")
{
    qvn::testing::RecordingTelemetry telemetry;
    GuideStore store(4, telemetry);
    MemoryPersistence persistence;

    CHECK_THROWS_AS(GuideCheckpoint(store, persistence, {}), std::invalid_argument);
}

TEST_CASE("A restart gets back the events that have not ended", "[application][guide][checkpoint]")
{
    Fixture fixture;
    fixture.persistence.loaded = {event(1, now - 1h, 2h, "on"), event(2, now + 1h, 1h, "later"), event(3, now - 3h, 1h, "ended")};

    const auto taken = fixture.checkpoint.restore();

    CHECK(taken == 2);
    CHECK(fixture.store.size() == 2);
    CHECK(fixture.persistence.loads == 1);
}

TEST_CASE("A snapshot of events that have all ended restores none", "[application][guide][checkpoint]")
{
    Fixture fixture;
    fixture.persistence.loaded = {event(1, now - 5h, 1h), event(2, now - 3h, 1h)};

    CHECK(fixture.checkpoint.restore() == 0);
    CHECK(fixture.store.size() == 0);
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
}

TEST_CASE("Nothing stored since the last write means nothing is written again", "[application][guide][checkpoint]")
{
    Fixture fixture;
    static_cast<void>(fixture.store.put(event(1, now, 1h), now));
    REQUIRE(fixture.checkpoint.save() == GuideSaveOutcome::saved);

    CHECK(fixture.checkpoint.save() == GuideSaveOutcome::unchanged);
    CHECK(fixture.persistence.saves == 1);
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

TEST_CASE("A refused write is tried again at the next call and the store is unharmed", "[application][guide][checkpoint]")
{
    Fixture fixture;
    static_cast<void>(fixture.store.put(event(1, now, 1h), now));
    fixture.persistence.refuse = true;

    CHECK(fixture.checkpoint.save() == GuideSaveOutcome::refused);
    CHECK(fixture.checkpoint.save() == GuideSaveOutcome::refused);
    fixture.persistence.refuse = false;
    CHECK(fixture.checkpoint.save() == GuideSaveOutcome::saved);
    CHECK(fixture.store.size() == 1);
    CHECK(fixture.persistence.saves == 3);
}

TEST_CASE("An empty store before any write is written once, as an empty guide", "[application][guide][checkpoint]")
{
    Fixture fixture;

    CHECK(fixture.checkpoint.save() == GuideSaveOutcome::saved);
    CHECK(fixture.persistence.written.empty());
    CHECK(fixture.checkpoint.save() == GuideSaveOutcome::unchanged);
}

TEST_CASE("Every save outcome has a code", "[application][guide][checkpoint]")
{
    CHECK(code_of(GuideSaveOutcome::saved) == "saved");
    CHECK(code_of(GuideSaveOutcome::unchanged) == "unchanged");
    CHECK(code_of(GuideSaveOutcome::refused) == "refused");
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
