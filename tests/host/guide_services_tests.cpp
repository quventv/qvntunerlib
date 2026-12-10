#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>
#include <regex>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <httplib.h>

#include "../application/teletext_session_fakes.hpp"
#include "../delivery/native_api_doubles.hpp"
#include "application/lineup_guide.hpp"
#include "application/silent_diagnostics.hpp"
#include "delivery/native_api_frontend.hpp"
#include "delivery/scan_desk.hpp"
#include "host/file_guide_persistence.hpp"
#include "host/guide_services.hpp"
#include "host/native_routes.hpp"
#include "host/passport_services.hpp"
#include "host/teletext_services.hpp"
#include "manual_steady_clock.hpp"
#include "precondition_trap.hpp"
#include "recording_telemetry.hpp"
#include "scratch_path.hpp"

using namespace qvn;
using namespace std::chrono_literals;

namespace {

/// @brief Reads nothing: a refresh is never started in these cases.
class UnusedReception final : public application::ReceptionFactory {
public:
    std::unique_ptr<application::MultiplexStream> stream(std::size_t, application::PacketFanOut&) override { return nullptr; }
    std::unique_ptr<application::ServiceFilter> filter(domain::ServiceId) override { return nullptr; }
};

application::Channel channel(std::uint32_t number)
{
    const auto carrier = std::make_shared<domain::TerrestrialMultiplex>(domain::Frequency::from_hertz(474'000'000).value(), 8'000'000u, std::nullopt);
    return application::Channel{application::NumberedService{application::ScannedService{1, 1, domain::ServiceId(1), std::nullopt, "n"}, number}, carrier};
}

application::GuideEvent coming(std::uint16_t id)
{
    const auto now = std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now());
    return application::GuideEvent{1, 1, domain::ServiceId(1), id, now + 1h, 1h, "t", ""};
}

/// @brief What the host builds around the guide, in the order it builds it.
struct Host {
    explicit Host(const std::filesystem::path& data = {}, std::chrono::milliseconds interval = 1h, const application::SteadyClock* clock = nullptr)
        : steady(clock ? *clock : system_steady),
          services(
              {.lineup = lineup, .sharing = sharing, .events = events, .network = network, .wall = wall, .steady = steady,
                  .reception = reception, .diagnostics = diagnostics, .log = log},
              {.data = data, .most_events = 64, .save_interval = interval})
    {
    }

    std::shared_ptr<application::Diagnostics> diagnostics = std::make_shared<application::SilentDiagnostics>();
    std::shared_ptr<spdlog::logger> log = std::make_shared<spdlog::logger>("guide-services");
    application::Lineup lineup;
    application::MultiplexSharing sharing{1, 4s};
    testing::RecordingTelemetry telemetry;
    application::GuideStore events{64, telemetry};
    const application::SystemWallClock wall;
    const application::SystemSteadyClock system_steady;
    const application::SteadyClock& steady;
    application::NetworkClock network{wall, *diagnostics};
    UnusedReception reception;
    host::GuideServices services;
};

/// @brief Reads the routes the native interface document puts in its table, with the placeholders filled.
std::vector<std::pair<std::string, std::string>> documented_routes()
{
    const std::ifstream file(QVN_NATIVE_API_DOC);
    std::stringstream text;
    text << file.rdbuf();
    std::vector<std::pair<std::string, std::string>> routes;
    std::set<std::string> seen;
    const std::regex row(R"(^\| `(GET|POST|DELETE) (/[^` ]*)`)");
    std::string line;
    while (std::getline(text, line)) {
        std::smatch parts;
        if (!std::regex_search(line, parts, row)) { continue; }
        std::string path = parts[2];
        path = std::regex_replace(path, std::regex("<number>"), "1");
        path = std::regex_replace(path, std::regex("<n>"), "0");
        path = std::regex_replace(path, std::regex("<id>"), "lease");
        path = std::regex_replace(path, std::regex(R"(\[/<subcode>\])"), "");
        path = std::regex_replace(path, std::regex("<page>"), "100");
        if (seen.insert(parts[1].str() + path).second) { routes.emplace_back(parts[1], "/api/v1" + path); }
    }
    return routes;
}

} // namespace

TEST_CASE("Every route the native interface document describes is mounted on the graph the host composes", "[host][guide][composition]")
{
    Host host;
    host.lineup.replace({channel(1)});
    testing::SettableDevices devices;
    devices.present = {{"/dev/dvb/adapter0/frontend0", "", {"DVB-T"}}};
    host::PassportServices passports({devices, host.diagnostics}, {"no-such-socket", 50ms, nullptr});
    testing::ScriptedStreams channel_streams;
    host::TeletextServices teletext({channel_streams, host.lineup, host.system_steady, host.diagnostics}, host::TeletextServices::Options{testing::limits(), {}});
    testing::ScriptedScans scans;
    const application::SignalBoard signal(1);
    application::DisabledRecordingLeases recordings;
    const application::LineupGuide guide(host.lineup, host.events);
    auto groups = host::native_routes(host.services, passports, teletext);
    delivery::NativeApiFrontend api(guide, host.lineup, delivery::ScanDesk(scans), recordings, "", signal, devices, host.diagnostics,
        delivery::NativeApiFrontend::default_signal_pace, {}, std::move(groups));
    const auto port = api.start("127.0.0.1", 0).value();
    const auto routes = documented_routes();
    REQUIRE(routes.size() >= 15);

    for (const auto& [method, path] : routes) {
        INFO(method << ' ' << path);
        httplib::Client client("127.0.0.1", port);
        const auto answer = method == "GET" ? client.Get(path) : method == "POST" ? client.Post(path, "", "application/json") : client.Delete(path);
        REQUIRE(answer);
        CHECK(answer->status != 404);
    }
}

TEST_CASE("The routes of the line-up, the guide and the refresh are the ones the document names", "[host][guide][composition]")
{
    const auto routes = documented_routes();
    const auto has = [&](const std::string& method, const std::string& path) {
        return std::ranges::find(routes, std::pair<std::string, std::string>{method, path}) != routes.end();
    };

    CHECK(has("GET", "/api/v1/channels/1"));
    CHECK(has("GET", "/api/v1/guide/now"));
    CHECK(has("GET", "/api/v1/guide/clock"));
    CHECK(has("GET", "/api/v1/guide/refresh"));
    CHECK(has("POST", "/api/v1/guide/refresh"));
    CHECK(has("DELETE", "/api/v1/guide/refresh"));
    CHECK(has("GET", "/api/v1/devices/0/capabilities"));
    CHECK(has("GET", "/api/v1/channels/0/teletext"));
    CHECK(has("GET", "/api/v1/channels/0/teletext/100"));
    CHECK(has("GET", "/api/v1/channels/0/teletext/events"));
    CHECK(has("GET", "/api/v1/channels/0/teletext/subtitles/100"));
}

TEST_CASE("The guide of an earlier run is back before anything is served", "[host][guide][composition]")
{
    const testing::ScratchPath folder("qvn-guide-services");
    std::filesystem::create_directories(folder.path());
    {
        host::FileGuidePersistence earlier(folder.path(), std::make_shared<spdlog::logger>("earlier"));
        const std::vector<application::GuideEvent> events{coming(1), coming(2)};
        REQUIRE(earlier.save(events, std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now())));
    }

    const Host host(folder.path());

    CHECK(host.services.restored() == 2);
    CHECK_FALSE(host.services.saving());
    CHECK(host.events.size() == 2);
    std::error_code ignored;
    std::filesystem::remove_all(folder.path(), ignored);
}

TEST_CASE("What the guide gathered is on disk when the services are destroyed", "[host][guide][composition]")
{
    const testing::ScratchPath folder("qvn-guide-services");
    std::filesystem::create_directories(folder.path());
    {
        Host host(folder.path());
        host.services.start_saving();
        REQUIRE(host.events.put(coming(7), std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now())) == application::GuidePutResult::stored);
    }

    host::FileGuidePersistence later(folder.path(), std::make_shared<spdlog::logger>("later"));
    const auto kept = later.load();

    REQUIRE(kept.size() == 1);
    CHECK(kept.front().event == 7);
    std::error_code ignored;
    std::filesystem::remove_all(folder.path(), ignored);
}

TEST_CASE("The events present when saving starts are on disk with the clock unmoved", "[host][guide][composition]")
{
    const testing::ScratchPath folder("qvn-guide-services");
    std::filesystem::create_directories(folder.path());
    testing::ManualSteadyClock clock;
    Host host(folder.path(), 60s, &clock);
    REQUIRE(host.events.put(coming(5), std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now())) == application::GuidePutResult::stored);

    host.services.start_saving();
    REQUIRE(clock.until_paused(1));

    host::FileGuidePersistence reader(folder.path(), std::make_shared<spdlog::logger>("reader"));
    const auto kept = reader.load();
    REQUIRE(kept.size() == 1);
    CHECK(kept.front().event == 5);
    CHECK(host.services.saving());
    std::error_code ignored;
    std::filesystem::remove_all(folder.path(), ignored);
}

TEST_CASE("Starting to save twice keeps one saver", "[host][guide][composition]")
{
    const testing::ScratchPath folder("qvn-guide-services");
    std::filesystem::create_directories(folder.path());
    testing::ManualSteadyClock clock;
    Host host(folder.path(), 60s, &clock);

    host.services.start_saving();
    host.services.start_saving();
    REQUIRE(clock.until_paused(1));

    CHECK_FALSE(clock.until_paused(2, 50ms));
    std::error_code ignored;
    std::filesystem::remove_all(folder.path(), ignored);
}

TEST_CASE("A missing diagnostics port or logger is a violated precondition", "[host][guide][composition][precondition]")
{
    const qvn::testing::PreconditionTrap trap;
    Host host;
    const host::GuideServices::Options options{.data = {}, .most_events = 64};
    const auto services = [&](std::shared_ptr<application::Diagnostics> diagnostics, std::shared_ptr<spdlog::logger> log) {
        return host::GuideServices(
            {.lineup = host.lineup, .sharing = host.sharing, .events = host.events, .network = host.network, .wall = host.wall,
                .steady = host.steady, .reception = host.reception, .diagnostics = std::move(diagnostics), .log = std::move(log)},
            options);
    };

    CHECK_THROWS_AS(services(nullptr, host.log), qvn::testing::PreconditionViolation);
    CHECK_THROWS_AS(services(host.diagnostics, nullptr), qvn::testing::PreconditionViolation);
}

TEST_CASE("Without a data folder no snapshot is kept, nothing is restored and no saver starts", "[host][guide][composition]")
{
    Host host;

    host.services.start_saving();

    CHECK(host.services.restored() == 0);
    CHECK_FALSE(host.services.saving());
}