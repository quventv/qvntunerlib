#include <chrono>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "../support/recording_telemetry.hpp"
#include "application/guide_store.hpp"
#include "application/network_clock.hpp"

using namespace qvn::application;
using namespace std::chrono_literals;

namespace {

const std::chrono::sys_seconds noon = std::chrono::sys_days(std::chrono::year(2026) / 12 / 7) + 12h;

/// @brief Keeps what it is told, and can refuse to take it.
class Reports final : public Telemetry {
public:
    void report(TelemetryLevel level, std::string_view site, std::string_view) override
    {
        if (refuse) { throw std::runtime_error("fixture failure"); }
        sites.push_back((level == TelemetryLevel::warning ? "warning " : "error ") + std::string(site));
    }
    std::vector<std::string> sites;
    bool refuse = false;
};

} // namespace

TEST_CASE("Before a time table is read nothing is known", "[application][clock]")
{
    Reports reports;
    const NetworkClock clock(reports);

    const auto reading = clock.read();

    CHECK_FALSE(reading.known);
    CHECK_FALSE(reading.suspect);
}

TEST_CASE("A local clock within the tolerance is known and is not reported", "[application][clock]")
{
    Reports reports;
    NetworkClock clock(reports);

    clock.observe(noon + 90s, noon);

    const auto reading = clock.read();
    CHECK(reading.known);
    CHECK(reading.skew == 90s);
    CHECK(reading.observed == noon);
    CHECK_FALSE(reading.suspect);
    CHECK(reports.sites.empty());
}

TEST_CASE("The tolerance is inclusive and the second past it is wrong, on either side", "[application][clock]")
{
    Reports reports;
    NetworkClock clock(reports);

    clock.observe(noon + NetworkClock::tolerance, noon);
    CHECK_FALSE(clock.read().suspect);
    clock.observe(noon - NetworkClock::tolerance, noon);
    CHECK_FALSE(clock.read().suspect);
    clock.observe(noon + NetworkClock::tolerance + 1s, noon);
    CHECK(clock.read().suspect);
    clock.observe(noon, noon);
    clock.observe(noon - NetworkClock::tolerance - 1s, noon);
    CHECK(clock.read().suspect);
}

TEST_CASE("A clock that turns wrong is reported once, and again only after it has been right", "[application][clock]")
{
    Reports reports;
    NetworkClock clock(reports);

    clock.observe(noon + 3h, noon);
    clock.observe(noon + 3h + 30s, noon + 30s);
    clock.observe(noon + 3h + 60s, noon + 60s);
    const auto once = reports.sites.size();
    clock.observe(noon + 90s, noon + 90s);
    clock.observe(noon + 4h, noon + 120s);

    CHECK(once == 1);
    CHECK(reports.sites == std::vector<std::string>{"warning clock.skew", "warning clock.skew"});
}

TEST_CASE("The last observation is the one that stands", "[application][clock]")
{
    Reports reports;
    NetworkClock clock(reports);

    clock.observe(noon + 5s, noon);
    clock.observe(noon + 40s + 7s, noon + 40s);

    const auto reading = clock.read();
    CHECK(reading.skew == 7s);
    CHECK(reading.observed == noon + 40s);
}

TEST_CASE("A receiver of reports that fails does not stop the comparison", "[application][clock]")
{
    Reports reports;
    reports.refuse = true;
    NetworkClock clock(reports);

    CHECK_NOTHROW(clock.observe(noon + 5h, noon));

    CHECK(clock.read().suspect);
}

TEST_CASE("Observations from several threads leave a whole reading", "[application][clock]")
{
    Reports reports;
    NetworkClock clock(reports);
    std::vector<std::thread> threads;
    for (int each = 0; each < 4; ++each) {
        threads.emplace_back([&clock, each] {
            for (int at = 0; at < 200; ++at) { clock.observe(noon + std::chrono::seconds(each), noon); }
        });
    }
    for (auto& thread : threads) { thread.join(); }

    const auto reading = clock.read();

    CHECK(reading.known);
    CHECK(reading.skew >= 0s);
    CHECK(reading.skew <= 3s);
    CHECK(reading.observed == noon);
}

TEST_CASE("The guide store holds the clock its receptions feed and reports through its own telemetry", "[application][clock]")
{
    qvn::testing::RecordingTelemetry telemetry;
    GuideStore store(4, telemetry);

    store.network_clock().observe(noon + 1h, noon);

    CHECK(store.network_clock().read().suspect);
    CHECK(static_cast<const GuideStore&>(store).network_clock().read().known);
    CHECK(telemetry.count == 1);
}
