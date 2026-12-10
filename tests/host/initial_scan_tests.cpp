#include <array>

#include <catch2/catch_test_macros.hpp>

#include "host/initial_scan.hpp"

using qvn::application::LineupOrigin;
using qvn::host::HostMode;
using qvn::host::InitialScan;
using qvn::host::InitialScanChoice;

TEST_CASE("A console host with a restored line-up serves it at once and scans in the background", "[host][startup]")
{
    CHECK(InitialScanChoice().of(HostMode::console, LineupOrigin::restored) == InitialScan::in_background);
}

TEST_CASE("A console host with nothing restored scans before it serves", "[host][startup]")
{
    CHECK(InitialScanChoice().of(HostMode::console, LineupOrigin::empty) == InitialScan::before_serving);
}

TEST_CASE("A service scans in the background whatever it restored", "[host][startup]")
{
    for (const auto origin : {LineupOrigin::empty, LineupOrigin::restored}) {
        CHECK(InitialScanChoice().of(HostMode::service, origin) == InitialScan::in_background);
    }
}

TEST_CASE("A child never scans unasked", "[host][startup]")
{
    for (const auto origin : {LineupOrigin::empty, LineupOrigin::restored}) {
        CHECK(InitialScanChoice().of(HostMode::child, origin) == InitialScan::none);
    }
}