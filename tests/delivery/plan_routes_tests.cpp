#include <chrono>
#include <fstream>
#include <memory>
#include <string>
#include <utility>

#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

#include "../support/precondition_trap.hpp"
#include "application/band_plan_registry.hpp"
#include "application/silent_diagnostics.hpp"
#include "delivery/plan_routes.hpp"
#include "served_routes.hpp"

using namespace qvn;
using namespace std::chrono_literals;

namespace {

/// @brief Reads the shared cases.
/// @return The document.
nlohmann::json cases()
{
    std::ifstream file(QVN_CONTRACT_DIR "/scanPlansCases.json");
    return nlohmann::json::parse(file);
}

} // namespace

TEST_CASE("The plans of the compiled table are served as the shared case states them", "[delivery][plans][contract]")
{
    const auto registry = application::BandPlanRegistry::embedded();
    delivery::PlanRoutes routes(registry, 8000ms, std::make_shared<application::SilentDiagnostics>());
    testing::Served served(routes);

    const auto answer = served.get("/api/v1/scan/plans");

    REQUIRE(answer);
    CHECK(answer->status == 200);
    CHECK(answer->body == cases().at("plans").at("body").get<std::string>());
}

TEST_CASE("A plan of a replaced table that names no country has an empty list and its own estimate", "[delivery][plans][contract]")
{
    const auto parsed = application::BandPlanRegistry::parse("lab terrestrial 474000000/8000000*1");
    REQUIRE(parsed.has_value());
    delivery::PlanRoutes routes(*parsed, 8000ms, std::make_shared<application::SilentDiagnostics>());
    testing::Served served(routes);

    const auto answer = served.get("/api/v1/scan/plans");

    REQUIRE(answer);
    CHECK(answer->body == cases().at("planWithoutCountry").at("body").get<std::string>());
}

TEST_CASE("The estimate follows the wait for a lock and rounds up to the second", "[delivery][plans]")
{
    const auto parsed = application::BandPlanRegistry::parse("lab terrestrial 474000000/8000000*1");
    REQUIRE(parsed.has_value());
    // One channel, two candidates: twice the wait, rounded up.
    const std::pair<std::chrono::milliseconds, int> waits[] = {{1ms, 1}, {500ms, 1}, {501ms, 2}, {1000ms, 2}, {1001ms, 3}};
    for (const auto& [wait, seconds] : waits) {
        INFO(wait.count());
        delivery::PlanRoutes routes(*parsed, wait, std::make_shared<application::SilentDiagnostics>());
        testing::Served served(routes);

        const auto document = nlohmann::json::parse(served.get("/api/v1/scan/plans")->body);

        CHECK(document.at(0).at("carriers") == 1);
        CHECK(document.at(0).at("estimatedSeconds") == seconds);
    }
}

TEST_CASE("The route names itself in the log and needs a diagnostics port", "[delivery][plans][isolated]")
{
    const auto registry = application::BandPlanRegistry::embedded();
    delivery::PlanRoutes routes(registry, 8000ms, std::make_shared<application::SilentDiagnostics>());
    httplib::Request request;
    request.path = "/api/v1/scan/plans";
    httplib::Request other;
    other.path = "/api/v1/scan";

    CHECK(routes.log_route(request) == "/api/v1/scan/plans");
    CHECK_FALSE(routes.log_route(other).has_value());
    const qvn::testing::PreconditionTrap trap;
    CHECK_THROWS_AS(delivery::PlanRoutes(registry, 8000ms, nullptr), qvn::testing::PreconditionViolation);
}