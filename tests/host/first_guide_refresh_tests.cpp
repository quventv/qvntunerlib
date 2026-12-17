#include <atomic>
#include <chrono>
#include <expected>
#include <optional>

#include <catch2/catch_test_macros.hpp>

#include "../support/recording_diagnostics.hpp"
#include "host/first_guide_refresh.hpp"

using namespace qvn;
using application::GuideRefreshStartError;
using host::FirstRefresh;

namespace {

/// @brief Says the scan runs or not, as a case sets.
class SetScan final : public application::ScanStatusSource {
public:
    /// @inheritdoc
    [[nodiscard]] application::ScanStatus status() const override
    {
        application::ScanStatus status;
        status.running = running;
        return status;
    }
    /// @brief Whether the scan runs.
    std::atomic<bool> running{true};
};

/// @brief Counts the starts and refuses when told to.
class CountingRefresh final : public application::GuideRefreshControl {
public:
    /// @inheritdoc
    std::expected<void, GuideRefreshStartError> start() override
    {
        ++starts;
        if (refusal) { return std::unexpected(*refusal); }
        return {};
    }
    /// @inheritdoc
    void request_stop() noexcept override {}
    /// @inheritdoc
    [[nodiscard]] application::GuideRefreshStatus status() const override { return {}; }

    /// @brief How many starts were asked.
    int starts = 0;
    /// @brief The refusal a start gives, or nothing to accept it.
    std::optional<GuideRefreshStartError> refusal;
};

/// @brief The first refresh over a scan and a refresh it can set.
struct Fixture {
    /// @brief Makes the first refresh.
    /// @param wanted Whether the guide held no event.
    explicit Fixture(FirstRefresh wanted) : first(scans, refresh, diagnostics, wanted) {}

    /// @brief The scan.
    SetScan scans;
    /// @brief The refresh.
    CountingRefresh refresh;
    /// @brief The lines written.
    testing::RecordingDiagnostics diagnostics;
    /// @brief The first refresh.
    host::FirstGuideRefresh first;
};

} // namespace

TEST_CASE("An empty guide gets one refresh once the first scan has ended, and not before", "[host][guide][first-refresh]")
{
    Fixture fixture(FirstRefresh::wanted);

    fixture.first.poll();
    fixture.first.poll();
    CHECK(fixture.refresh.starts == 0);

    fixture.scans.running = false;
    fixture.first.poll();
    fixture.first.poll();
    fixture.first.poll();

    CHECK(fixture.refresh.starts == 1);
    CHECK(fixture.diagnostics.count(application::DiagnosticLevel::info, "guide.first_refresh") == 1);
    CHECK(fixture.diagnostics.last_message("guide.first_refresh") == "A guide refresh was started: the guide held no event.");
}

TEST_CASE("Only a host that serves before it has read a guide, and holds no event, wants a first refresh", "[host][guide][first-refresh]")
{
    using host::InitialScan;
    const host::FirstRefreshChoice choice;
    constexpr std::chrono::seconds listening{20};
    CHECK(choice.of(InitialScan::serve_restored, 0, listening) == FirstRefresh::wanted);
    CHECK(choice.of(InitialScan::in_background, 0, listening) == FirstRefresh::wanted);
    CHECK(choice.of(InitialScan::before_serving, 0, listening) == FirstRefresh::unwanted);
    CHECK(choice.of(InitialScan::none, 0, listening) == FirstRefresh::unwanted);
    for (const auto initial : {InitialScan::serve_restored, InitialScan::in_background, InitialScan::before_serving, InitialScan::none}) {
        CHECK(choice.of(initial, 1, listening) == FirstRefresh::unwanted);
    }
}

TEST_CASE("A host told to skip the guide read at start asks for no first refresh", "[host][guide][first-refresh]")
{
    using host::InitialScan;
    const host::FirstRefreshChoice choice;
    for (const auto initial : {InitialScan::serve_restored, InitialScan::in_background}) {
        CHECK(choice.of(initial, 0, std::chrono::seconds::zero()) == FirstRefresh::unwanted);
    }
}

TEST_CASE("A guide that holds events gets no refresh of its own", "[host][guide][first-refresh]")
{
    Fixture fixture(FirstRefresh::unwanted);

    fixture.scans.running = false;
    fixture.first.poll();
    fixture.first.poll();

    CHECK(fixture.refresh.starts == 0);
}

TEST_CASE("A refresh that is refused is not asked again and the refusal is written", "[host][guide][first-refresh]")
{
    Fixture fixture(FirstRefresh::wanted);
    fixture.refresh.refusal = GuideRefreshStartError::empty_lineup;
    fixture.scans.running = false;

    fixture.first.poll();
    fixture.first.poll();

    CHECK(fixture.refresh.starts == 1);
    CHECK(fixture.diagnostics.last_message("guide.first_refresh_refused") == "The first guide refresh was not started: guide.refresh_empty_lineup.");
}

TEST_CASE("A refusal for want of a worker is asked again at the next poll, and a start ends the asking", "[host][guide][first-refresh]")
{
    Fixture fixture(FirstRefresh::wanted);
    fixture.refresh.refusal = GuideRefreshStartError::worker_unavailable;
    fixture.scans.running = false;

    fixture.first.poll();
    fixture.refresh.refusal.reset();
    fixture.first.poll();
    fixture.first.poll();

    CHECK(fixture.refresh.starts == 2);
    CHECK(fixture.diagnostics.count(application::DiagnosticLevel::info, "guide.first_refresh_refused") == 1);
    CHECK(fixture.diagnostics.count(application::DiagnosticLevel::info, "guide.first_refresh") == 1);
}

TEST_CASE("A refusal that keeps coming for want of a worker is asked a bounded number of times", "[host][guide][first-refresh]")
{
    Fixture fixture(FirstRefresh::wanted);
    fixture.refresh.refusal = GuideRefreshStartError::worker_unavailable;
    fixture.scans.running = false;

    for (unsigned poll = 0; poll < 3 * host::FirstGuideRefresh::most_attempts; ++poll) { fixture.first.poll(); }

    CHECK(fixture.refresh.starts == static_cast<int>(host::FirstGuideRefresh::most_attempts));
}

TEST_CASE("A refresh already running ends the asking at once", "[host][guide][first-refresh]")
{
    Fixture fixture(FirstRefresh::wanted);
    fixture.refresh.refusal = GuideRefreshStartError::already_running;
    fixture.scans.running = false;

    fixture.first.poll();
    fixture.first.poll();

    CHECK(fixture.refresh.starts == 1);
}