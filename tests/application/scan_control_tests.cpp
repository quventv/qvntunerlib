#include <catch2/catch_test_macros.hpp>

#include "application/scan_control.hpp"
#include "domain/frequency.hpp"

using namespace qvn::application;

TEST_CASE("Every refusal to scan has its own stable code", "[application][scan]")
{
    CHECK(code_of(ScanStartError::already_running) == "scan.already_running");
    CHECK(code_of(ScanStartError::tuner_busy) == "tuner.busy");
    CHECK(code_of(ScanStartError::generation_exhausted) == "scan.generation_exhausted");
    CHECK(code_of(ScanStartError::persistence_refused) == "scan.persistence_refused");
    CHECK(code_of(ScanStartError::worker_unavailable) == "scan.worker_unavailable");
    CHECK(code_of(static_cast<ScanStartError>(99)) == "scan.unknown");
}

TEST_CASE("Every outcome of a scan has its own stable code", "[application][scan]")
{
    CHECK(code_of(ScanOutcome::none) == "none");
    CHECK(code_of(ScanOutcome::completed) == "completed");
    CHECK(code_of(ScanOutcome::interrupted) == "interrupted");
    CHECK(code_of(ScanOutcome::nothing_found) == "nothing_found");
    CHECK(code_of(static_cast<ScanOutcome>(99)) == "unknown");
}

TEST_CASE("A band entry equals another only with the same frequency and the same result", "[application][scan]")
{
    const auto low = qvn::domain::Frequency::from_hertz(474'000'000).value();
    const auto high = qvn::domain::Frequency::from_hertz(482'000'000).value();
    const ScanBandEntry pending{low, std::nullopt};
    CHECK(pending == ScanBandEntry{low, std::nullopt});
    CHECK(pending != ScanBandEntry{high, std::nullopt});
    CHECK(pending != ScanBandEntry{low, 0});
    CHECK(ScanBandEntry{low, 3} == ScanBandEntry{low, 3});
    CHECK(ScanBandEntry{low, 3} != ScanBandEntry{low, 4});
}

TEST_CASE("A scan status that nothing wrote reads as a scan that never ran", "[application][scan]")
{
    const ScanStatus status;
    CHECK_FALSE(status.running);
    CHECK(status.asked == 0);
    CHECK(status.total == 0);
    CHECK(status.services == 0);
    CHECK(status.outcome == ScanOutcome::none);
    CHECK_FALSE(status.resumed_from.has_value());
    CHECK(status.issues.empty());
    CHECK(status.band.empty());
    CHECK(status.preview.empty());
    CHECK(status.generation == 0);
    CHECK_FALSE(status.start_refusal.has_value());
}
