#include <chrono>

#include <catch2/catch_test_macros.hpp>

#include "../support/present.hpp"
#include "application/drop_report.hpp"

using namespace std::chrono_literals;
using qvn::application::DropReport;
using Clock = DropReport::Clock;

namespace {

/// @brief The instant the cases start at.
constexpr Clock::time_point start{std::chrono::seconds(1000)};

} // namespace

TEST_CASE("Nothing is told while nothing was dropped", "[application][dropreport]")
{
    DropReport report;

    CHECK_FALSE(report.due(0, start).has_value());
    CHECK_FALSE(report.due(0, start + 1h).has_value());
}

TEST_CASE("The first drops are told at once, with their number", "[application][dropreport]")
{
    DropReport report;

    const auto first = report.due(3, start);

    REQUIRE(first.has_value());
    CHECK(qvn::testing::present(first) == 3);
}

TEST_CASE("Drops that come soon after a telling wait for the interval and are told together", "[application][dropreport]")
{
    DropReport report;
    REQUIRE(report.due(3, start).has_value());

    CHECK_FALSE(report.due(5, start + DropReport::interval - 1ms).has_value());
    const auto later = report.due(9, start + DropReport::interval);

    REQUIRE(later.has_value());
    CHECK(qvn::testing::present(later) == 6);
    CHECK_FALSE(report.due(9, start + 1h).has_value());
}

TEST_CASE("After a restart the count begins again and the interval still holds", "[application][dropreport]")
{
    DropReport report;
    REQUIRE(report.due(40, start).has_value());

    report.restart();

    CHECK_FALSE(report.due(2, start + 1s).has_value());
    const auto later = report.due(2, start + DropReport::interval);
    REQUIRE(later.has_value());
    CHECK(qvn::testing::present(later) == 2);
}
