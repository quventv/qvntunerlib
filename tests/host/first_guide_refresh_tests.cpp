#include <atomic>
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
    [[nodiscard]] application::ScanStatus status() const override
    {
        application::ScanStatus status;
        status.running = running;
        status.start_refusal = refusal;
        return status;
    }
    std::atomic<bool> running{true};
    std::optional<application::ScanStartError> refusal;
};

/// @brief Counts the starts and refuses when told to.
class CountingRefresh final : public application::GuideRefreshControl {
public:
    std::expected<void, GuideRefreshStartError> start() override
    {
        ++starts;
        if (refusal) { return std::unexpected(*refusal); }
        return {};
    }
    void request_stop() noexcept override {}
    [[nodiscard]] application::GuideRefreshStatus status() const override { return {}; }

    int starts = 0;
    std::optional<GuideRefreshStartError> refusal;
};

struct Fixture {
    explicit Fixture(FirstRefresh wanted) : first(scans, refresh, diagnostics, wanted) {}

    SetScan scans;
    CountingRefresh refresh;
    testing::RecordingDiagnostics diagnostics;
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
}

TEST_CASE("A scan that was refused leaves the guide alone and the refusal is named", "[host][guide][first-refresh]")
{
    Fixture fixture(FirstRefresh::wanted);
    fixture.scans.refusal = application::ScanStartError::persistence_refused;
    fixture.scans.running = false;

    fixture.first.poll();
    fixture.first.poll();

    CHECK(fixture.refresh.starts == 0);
    CHECK(fixture.diagnostics.last_message("guide.first_refresh_skipped") == "No guide refresh was started: the first scan was refused: scan.persistence_refused.");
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