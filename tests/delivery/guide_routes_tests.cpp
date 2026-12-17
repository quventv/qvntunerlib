#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <fstream>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

#include "../support/precondition_trap.hpp"
#include "../support/recording_diagnostics.hpp"
#include "application/network_clock.hpp"
#include "application/silent_diagnostics.hpp"
#include "delivery/guide_routes.hpp"
#include "delivery/native_api_frontend.hpp"
#include "memory_logos.hpp"
#include "native_api_doubles.hpp"
#include "settable_lineup.hpp"

using namespace qvn;
using namespace std::chrono_literals;
using application::GuideEvent;
using application::NumberedService;
using application::ScannedService;
using domain::ServiceId;

namespace {

/// @brief The instant the cases start from.
constexpr std::chrono::sys_seconds noon = std::chrono::sys_days(std::chrono::year(2026) / 12 / 7) + 12h;

/// @brief Serves the events a case sets.
class SettableEvents final : public application::GuideEventSource {
public:
    /// @inheritdoc
    std::vector<GuideEvent> events() const override
    {
        const std::scoped_lock lock(mutex);
        return held;
    }
    /// @inheritdoc
    void report_invalid() const noexcept override {}

    /// @brief Guards the events.
    mutable std::mutex mutex;
    /// @brief The events served.
    std::vector<GuideEvent> held;
};

/// @brief Tells the instant a case sets.
class SetWallClock final : public application::WallClock {
public:
    /// @inheritdoc
    [[nodiscard]] std::chrono::sys_seconds now() const override { return at.load(); }

    /// @brief The instant told.
    std::atomic<std::chrono::sys_seconds> at{noon};
};

/// @brief Serves the guide routes over a frontend on a free port.
struct Served {
    /// @brief Starts the frontend.
    Served()
        : signal(1), api(guide, lineup, logos, scans, recordings, "", signal, devices, std::make_shared<qvn::application::SilentDiagnostics>(),
              delivery::NativeApiFrontend::default_signal_pace, {},
              delivery::NativeApiFrontend::RouteGroups{std::make_shared<delivery::GuideRoutes>(lineup, events, network, wall, std::make_shared<qvn::application::SilentDiagnostics>())})
    {
        port = api.start("127.0.0.1", 0).value();
    }

    /// @brief Reads the guide on the air.
    /// @return The document.
    nlohmann::json get()
    {
        const auto reply = httplib::Client("127.0.0.1", port).Get("/api/v1/guide/now");
        REQUIRE(reply);
        REQUIRE(reply->status == 200);
        return nlohmann::json::parse(reply->body);
    }

    /// @brief The clock the guide reads.
    SetWallClock wall;
    /// @brief Keeps the lines the clock writes.
    testing::RecordingDiagnostics diagnostics;
    /// @brief The comparison of the clock with the network.
    application::NetworkClock network{wall, diagnostics};
    /// @brief The guide the frontend reads.
    testing::SettableGuide guide;
    /// @brief The logos the frontend reads.
    qvn::application::LogoArchive logos = qvn::testing::memory_logos();
    /// @brief The line-up the frontend reads.
    testing::SettableLineup lineup;
    /// @brief The events the routes read.
    SettableEvents events;
    /// @brief The scans the frontend controls.
    testing::ScriptedScans scans;
    /// @brief The signal the frontend reads.
    application::SignalBoard signal;
    /// @brief The devices the frontend lists.
    testing::SettableDevices devices;
    /// @brief The recording leases, disabled.
    application::DisabledRecordingLeases recordings;
    /// @brief The frontend under test.
    delivery::NativeApiFrontend api;
    /// @brief The port the frontend listens on.
    std::uint16_t port = 0;
};

/// @brief Makes an event of a service of the multiplex 8572.203.
/// @param service The service.
/// @param id The event identifier.
/// @param starts The start.
/// @param lasts The duration.
/// @param title The title.
/// @return The event.
GuideEvent event(std::uint16_t service, std::uint16_t id, std::chrono::sys_seconds starts, std::chrono::seconds lasts, std::string title)
{
    return GuideEvent{8572, 203, ServiceId(service), id, starts, lasts, std::move(title), "Breve"};
}

} // namespace

TEST_CASE("The guide on the air lists each channel with the event now and the next one", "[delivery][guide][now]")
{
    Served served;
    auto on_air = event(1, 10, noon - 30min, 1h, "In onda");
    on_air.details.extended_description = "Lungo";
    on_air.details.content = {{1, 3, 0}, {1, 4, 0}, {4, 0, 0}, {0, 0, 0}};
    on_air.details.ratings = {{"ITA", 11}, {"DEU", 0}, {"FRA", 16}};
    { const std::scoped_lock lock(served.lineup.mutex); served.lineup.listed = {NumberedService{ScannedService{8572, 203, ServiceId(1), std::nullopt, "Rai 1"}, 1}, NumberedService{ScannedService{8572, 203, ServiceId(2), std::nullopt, "Rai 2"}, 2}}; }
    { const std::scoped_lock lock(served.events.mutex); served.events.held = {on_air, event(1, 11, noon + 30min, 1h, "Dopo")}; }

    const auto document = served.get();

    REQUIRE(document.size() == 2);
    CHECK(document[0].at("number") == 1);
    CHECK(document[0].at("name") == "Rai 1");
    const auto& now = document[0].at("now");
    CHECK(now.at("event") == 10);
    CHECK(now.at("title") == "In onda");
    CHECK(now.at("description") == "Breve");
    CHECK(now.at("extendedDescription") == "Lungo");
    CHECK(now.at("start") == (noon - 30min).time_since_epoch().count());
    CHECK(now.at("stop") == (noon + 30min).time_since_epoch().count());
    CHECK(now.at("genres") == nlohmann::json::parse(R"(["Movie/Drama","Sports"])"));
    CHECK(now.at("ratings") == nlohmann::json::parse(R"([{"country":"ITA","age":14}])"));
    CHECK(document[0].at("next").at("title") == "Dopo");
    CHECK(document[1].at("now").is_null());
    CHECK(document[1].at("next").is_null());
}

TEST_CASE("The answer follows the clock", "[delivery][guide][now]")
{
    Served served;
    { const std::scoped_lock lock(served.lineup.mutex); served.lineup.listed = {NumberedService{ScannedService{8572, 203, ServiceId(1), std::nullopt, "Rai 1"}, 1}}; }
    { const std::scoped_lock lock(served.events.mutex); served.events.held = {event(1, 1, noon, 1h, "Primo"), event(1, 2, noon + 1h, 1h, "Secondo")}; }

    served.wall.at = noon + 30min;
    const auto first = served.get();
    served.wall.at = noon + 90min;
    const auto second = served.get();
    served.wall.at = noon + 3h;
    const auto over = served.get();

    CHECK(first[0].at("now").at("title") == "Primo");
    CHECK(first[0].at("next").at("title") == "Secondo");
    CHECK(second[0].at("now").at("title") == "Secondo");
    CHECK(second[0].at("next").is_null());
    CHECK(over[0].at("now").is_null());
}

TEST_CASE("An empty line-up answers an empty list", "[delivery][guide][now]")
{
    Served served;

    CHECK(served.get() == nlohmann::json::array());
}

TEST_CASE("The guide routes need a diagnostics port, and refuse its absence as a violated precondition", "[delivery][guide][now][precondition]")
{
    const qvn::testing::PreconditionTrap trap;
    const testing::SettableLineup lineup{};
    const SettableEvents events{};
    const SetWallClock wall{};
    testing::RecordingDiagnostics diagnostics;
    const application::NetworkClock network(wall, diagnostics);

    CHECK_THROWS_AS(delivery::GuideRoutes(lineup, events, network, wall, nullptr), qvn::testing::PreconditionViolation);
}

TEST_CASE("The guide route is logged by its own name and no other path is its", "[delivery][guide][now]")
{
    const testing::SettableLineup lineup{};
    const SettableEvents events{};
    const SetWallClock wall{};
    testing::RecordingDiagnostics diagnostics;
    const application::NetworkClock network(wall, diagnostics);
    const delivery::GuideRoutes routes(lineup, events, network, wall, std::make_shared<qvn::application::SilentDiagnostics>());
    httplib::Request now;
    now.path = "/api/v1/guide/now";
    httplib::Request other;
    other.path = "/api/v1/guide.xml";

    httplib::Request clock_request;
    clock_request.path = "/api/v1/guide/clock";

    CHECK(routes.log_route(now) == "/api/v1/guide/now");
    CHECK(routes.log_route(clock_request) == "/api/v1/guide/clock");
    CHECK_FALSE(routes.log_route(other).has_value());
}

TEST_CASE("The clock comparison says nothing known before a time table was read", "[delivery][guide][clock]")
{
    const Served served{};

    const auto reply = httplib::Client("127.0.0.1", served.port).Get("/api/v1/guide/clock");

    REQUIRE(reply);
    CHECK(reply->status == 200);
    CHECK(nlohmann::json::parse(reply->body) == nlohmann::json::parse(
        R"({"known":false,"skewSeconds":null,"observed":null,"suspect":false,"toleranceSeconds":120})"));
}

TEST_CASE("The clock comparison reports the skew, when it was seen and whether it is beyond the tolerance", "[delivery][guide][clock]")
{
    Served served;
    served.network.observe(noon + 45s);
    const auto narrow = httplib::Client("127.0.0.1", served.port).Get("/api/v1/guide/clock");
    served.wall.at = noon + 1min;
    served.network.observe(noon - 3h);
    const auto wide = httplib::Client("127.0.0.1", served.port).Get("/api/v1/guide/clock");

    REQUIRE(narrow);
    CHECK(nlohmann::json::parse(narrow->body) == nlohmann::json::parse(
        R"({"known":true,"skewSeconds":45,"observed":)" + std::to_string(noon.time_since_epoch().count()) + R"(,"suspect":false,"toleranceSeconds":120})"));
    REQUIRE(wide);
    CHECK(nlohmann::json::parse(wide->body).at("skewSeconds") == -(3 * 3600 + 60));
    CHECK(nlohmann::json::parse(wide->body).at("suspect") == true);
}

TEST_CASE("The guide window lists the events of one channel that overlap it, in order, and refuses a bad channel or window as the shared cases state", "[delivery][guide][window][contract]")
{
    std::ifstream file(QVN_CONTRACT_DIR "/guideWindowCases.json");
    const auto shared = nlohmann::json::parse(file);
    constexpr std::chrono::sys_seconds base{std::chrono::seconds(1700000000)};
    Served served;
    {
        const std::scoped_lock lock(served.lineup.mutex);
        served.lineup.listed = {NumberedService{ScannedService{8572, 203, ServiceId(1), std::nullopt, "Rai 1"}, 1},
            NumberedService{ScannedService{8572, 203, ServiceId(2), std::nullopt, "Rai 2"}, 2}};
    }
    {
        const std::scoped_lock lock(served.events.mutex);
        auto described = event(1, 13, base + 3h, 30min, "Descritto");
        described.details.series_crid = "crid://example.org/series-7";
        described.details.episode_crid = "crid://example.org/series-7/3";
        described.details.running_status = domain::RunningStatus::running;
        served.events.held = {event(1, 14, base + 24h, 30min, "Alla fine"), event(1, 10, base - 2h, 1h, "Prima"), event(1, 11, base - 30min, 1h, "Inizia prima"),
            described, event(1, 12, base + 24h - 30min, 30min, "Fino al bordo"), event(2, 20, base + 1h, 1h, "Altro canale"),
            event(1, 15, base - 1h, 1h, "Finisce al via")};
    }
    const auto answer = [&](const std::string& query) {
        const auto reply = httplib::Client("127.0.0.1", served.port).Get("/api/v1/guide?" + query);
        REQUIRE(reply);
        return std::pair{reply->status, reply->body};
    };

    for (const auto& entry : shared.at("window").at("accepted")) {
        INFO(entry.at("name").get<std::string>());
        const auto [status, body] = answer(entry.at("query").get<std::string>());
        REQUIRE(status == 200);
        const auto events = nlohmann::json::parse(body);
        REQUIRE(events.size() >= 3);
        CHECK(events[0].at("title") == "Inizia prima");
        CHECK(events[1].at("title") == "Descritto");
        CHECK(events[1].at("seriesCrid") == "crid://example.org/series-7");
        CHECK(events[1].at("episodeCrid") == "crid://example.org/series-7/3");
        CHECK(events[1].at("runningStatus") == "running");
        CHECK(events[0].at("seriesCrid").is_null());
        CHECK(events[0].at("runningStatus") == "undefined");
        std::vector<std::string> titles;
        for (const auto& each : events) { titles.push_back(each.at("title")); }
        for (const auto* out : {"Altro canale", "Prima"}) { CHECK(std::ranges::find(titles, out) == titles.end()); }
        const bool longest = entry.at("name") == "the longest window";
        CHECK((events.back().at("title") == "Alla fine") == longest);
    }
    // The edges the shared file declares: open at its end.
    const auto& edges = shared.at("window").at("edges");
    const auto [edge_status, edge_body] = answer(edges.at("window").get<std::string>());
    REQUIRE(edge_status == 200);
    std::vector<std::string> edge_titles;
    for (const auto& each : nlohmann::json::parse(edge_body)) { edge_titles.push_back(each.at("title")); }
    for (const auto& edge : edges.at("cases")) {
        INFO(edge.at("name").get<std::string>());
        const bool listed = std::ranges::find(edge_titles, edge.at("title").get<std::string>()) != edge_titles.end();
        CHECK(listed == edge.at("listed").get<bool>());
    }
    for (const auto& entry : shared.at("window").at("refused")) {
        INFO(entry.at("name").get<std::string>());
        const auto [status, body] = answer(entry.at("query").get<std::string>());
        CHECK(status == entry.at("status").get<int>());
        CHECK(body == R"({"code":")" + entry.at("code").get<std::string>() + R"("})");
    }
    const auto [status, body] = answer("channel=2&from=1700000000&to=1700000600");
    CHECK(status == 200);
    CHECK(body == "[]");
    // The last instants of the type make a window.
    const auto [last_status, last_body] = answer("channel=2&from=9223372036854775806&to=9223372036854775807");
    CHECK(last_status == 200);
    CHECK(last_body == "[]");
}
