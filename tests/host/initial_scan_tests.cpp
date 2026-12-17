#include <initializer_list>

#include <catch2/catch_test_macros.hpp>

#include "host/initial_scan.hpp"

using qvn::application::LineupOrigin;
using qvn::host::HostMode;
using qvn::host::InitialScan;
using qvn::host::InitialScanChoice;
using qvn::host::Rescan;

TEST_CASE("A host that restored a line-up serves it and leaves its tuner to the viewers", "[host][startup]")
{
    for (const auto mode : {HostMode::console, HostMode::service}) {
        CHECK(InitialScanChoice().of(mode, LineupOrigin::restored, Rescan::unasked) == InitialScan::serve_restored);
    }
}

TEST_CASE("A host asked to rescan serves what it restored and scans in the background", "[host][startup]")
{
    for (const auto mode : {HostMode::console, HostMode::service}) {
        CHECK(InitialScanChoice().of(mode, LineupOrigin::restored, Rescan::asked) == InitialScan::in_background);
    }
}

TEST_CASE("A console host with nothing restored scans before it serves", "[host][startup]")
{
    for (const auto rescan : {Rescan::unasked, Rescan::asked}) {
        CHECK(InitialScanChoice().of(HostMode::console, LineupOrigin::empty, rescan) == InitialScan::before_serving);
    }
}

TEST_CASE("A service with nothing restored serves at once and scans in the background", "[host][startup]")
{
    for (const auto rescan : {Rescan::unasked, Rescan::asked}) {
        CHECK(InitialScanChoice().of(HostMode::service, LineupOrigin::empty, rescan) == InitialScan::in_background);
    }
}

TEST_CASE("A child never scans unasked", "[host][startup]")
{
    for (const auto origin : {LineupOrigin::empty, LineupOrigin::restored}) {
        for (const auto rescan : {Rescan::unasked, Rescan::asked}) {
            CHECK(InitialScanChoice().of(HostMode::child, origin, rescan) == InitialScan::none);
        }
    }
}
