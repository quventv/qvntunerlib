#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <fstream>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

#include "application/silent_diagnostics.hpp"
#include "delivery/native_api_frontend.hpp"
#include "native_api_doubles.hpp"
#include "settable_lineup.hpp"

using namespace qvn::application;
using qvn::delivery::NativeApiFrontend;

namespace {

nlohmann::json cases()
{
    std::ifstream file(QVN_CONTRACT_DIR "/nativeApiCases.json");
    return nlohmann::json::parse(file);
}

// One served interface over what a case sets.
struct Served {
    /// @brief Says whether the interface can scan a plan a request names.
    enum class Plans { configured_only, named };

    Served(std::string token, std::size_t tuners, NativeApiFrontend::LogFailures failures = {}, Plans plans_offered = Plans::configured_only)
        : signal(tuners), api(guide, lineup,
              plans_offered == Plans::named ? qvn::delivery::ScanDesk(scans, scans, plans) : qvn::delivery::ScanDesk(scans),
              recordings, std::move(token), signal, devices, std::make_shared<qvn::application::SilentDiagnostics>(),
              NativeApiFrontend::default_signal_pace, std::move(failures))
    {
        port = api.start("127.0.0.1", 0).value();
    }

    std::string get(const std::string& path)
    {
        const auto answer = httplib::Client("127.0.0.1", port).Get(path);
        REQUIRE(answer);
        REQUIRE(answer->status == 200);
        return answer->body;
    }

    qvn::testing::SettableGuide guide;
    qvn::testing::SettableLineup lineup;
    qvn::testing::ScriptedScans scans;
    BandPlanRegistry plans = BandPlanRegistry::embedded();
    SignalBoard signal;
    qvn::testing::SettableDevices devices;
    DisabledRecordingLeases recordings;
    NativeApiFrontend api;
    std::uint16_t port = 0;
};

ScanOutcome outcome_of(const std::string& code)
{
    for (const ScanOutcome each : {ScanOutcome::none, ScanOutcome::completed, ScanOutcome::interrupted, ScanOutcome::nothing_found}) {
        if (code_of(each) == code) {
            return each;
        }
    }
    throw std::invalid_argument("the cases name an outcome this build does not know: " + code);
}

std::optional<SignalMeasure> measure_of(const nlohmann::json& stated)
{
    if (stated.is_null()) {
        return std::nullopt;
    }
    const std::string unit = stated.at("unit");
    for (const SignalUnit each : {SignalUnit::counter, SignalUnit::percent, SignalUnit::millidecibel}) {
        if (code_of(each) == unit) {
            return SignalMeasure{stated.at("value").get<long long>(), each};
        }
    }
    throw std::invalid_argument("the cases name a unit this build does not know: " + unit);
}

} // namespace

TEST_CASE("The shared cases state this build's version of the interface and its health", "[delivery][api][contract]")
{
    const auto shared = cases();
    std::atomic<std::uint64_t> log_failures{0};
    Served served("", 1, [&] { return log_failures.load(); });

    CHECK(shared.at("api").get<int>() == NativeApiFrontend::version);
    const auto expected_health = [](const nlohmann::json& row) {
        auto body = nlohmann::json::parse(row.at("body").get<std::string>());
        body["version"] = NativeApiFrontend::product_version;
        return body;
    };
    CHECK(nlohmann::json::parse(served.get(shared.at("health").at("path"))) == expected_health(shared.at("health")));
    const std::array origins{LineupOrigin::empty, LineupOrigin::restored, LineupOrigin::scanned};
    const auto& health = shared.at("healthOrigins");
    REQUIRE(health.size() == origins.size());
    for (std::size_t index = 0; index < origins.size(); ++index) {
        served.lineup.state_as(origins[index]);
        CHECK(nlohmann::json::parse(served.get(shared.at("health").at("path"))) == expected_health(health[index]));
    }
    const auto& refusal = shared.at("healthRefusal");
    served.lineup.state_as(LineupOrigin::restored);
    { const std::scoped_lock lock(served.scans.mutex); served.scans.current.start_refusal = ScanStartError::persistence_refused; }
    CHECK(nlohmann::json::parse(served.get(refusal.at("path"))) == expected_health(refusal));
    { const std::scoped_lock lock(served.scans.mutex); served.scans.current.start_refusal.reset(); }
    CHECK(nlohmann::json::parse(served.get(refusal.at("path"))) == expected_health(health[1]));
    const auto& logging = shared.at("healthLogFailures");
    served.lineup.state_as(LineupOrigin::empty);
    log_failures = logging.at("count").get<std::uint64_t>();
    CHECK(nlohmann::json::parse(served.get(logging.at("path"))) == expected_health(logging));
    log_failures = 0;
    CHECK(nlohmann::json::parse(served.get(logging.at("path"))) == expected_health(shared.at("health")));
}

TEST_CASE("A failed inventory is not reported as an empty device list", "[delivery][api][inventory]")
{
    Served served("", 1);
    CHECK(served.get("/api/v1/devices") == "[]");
    { const std::scoped_lock lock(served.devices.mutex); served.devices.failure = TunerError::failed; }
    const auto answer = httplib::Client("127.0.0.1", served.port).Get("/api/v1/devices");
    REQUIRE(answer);
    CHECK(answer->status == 503);
    CHECK(nlohmann::json::parse(answer->body).at("code") == "tuner.failed");
}

TEST_CASE("Every scan status of the shared cases is written byte for byte", "[delivery][api][contract]")
{
    const auto shared = cases();
    REQUIRE(shared.at("scan").size() >= 4);
    Served served("", 1);
    for (const auto& entry : shared.at("scan")) {
        INFO(entry.at("name").get<std::string>());
        ScanStatus current{entry.at("running"), entry.at("asked"), entry.at("total"), entry.at("services"),
            outcome_of(entry.at("outcome"))};
        current.generation = entry.at("generation").get<std::uint64_t>();
        if (entry.contains("resumedFrom") && !entry.at("resumedFrom").is_null()) {
            current.resumed_from = entry.at("resumedFrom").get<std::size_t>();
        }
        if (entry.contains("issues")) {
            for (const auto& issue : entry.at("issues")) {
                std::optional<qvn::domain::Plp> pipe;
                if (!issue.at("plp").is_null()) {
                    pipe = *qvn::domain::Plp::from(issue.at("plp").get<int>());
                }
                std::optional<MultiplexDelivery> delivery;
                for (const auto kind : {MultiplexDelivery::dvb_t, MultiplexDelivery::dvb_t2, MultiplexDelivery::dvb_c,
                         MultiplexDelivery::dvb_s, MultiplexDelivery::dvb_s2, MultiplexDelivery::atsc}) {
                    if (code_of(kind) == issue.at("delivery").get<std::string>()) {
                        delivery = kind;
                    }
                }
                std::optional<TunerError> reason;
                for (const auto error : {TunerError::busy, TunerError::no_signal, TunerError::gone, TunerError::failed,
                         TunerError::plp_required, TunerError::plp_unsupported}) {
                    if (code_of(error) == issue.at("code").get<std::string>()) {
                        reason = error;
                    }
                }
                REQUIRE(delivery);
                REQUIRE(reason);
                current.issues.push_back({MultiplexKey{
                    *qvn::domain::Frequency::from_hertz(issue.at("frequency").get<std::uint64_t>()), pipe, {}, *delivery, 8'000'000, 0}, *reason});
            }
        }
        for (const auto& group : entry.at("band")) {
            std::optional<std::size_t> channels;
            if (!group.at("channels").is_null()) { channels = group.at("channels").get<std::size_t>(); }
            current.band.push_back({*qvn::domain::Frequency::from_hertz(group.at("frequency").get<std::uint64_t>()), channels});
        }
        current.preview = entry.at("preview").get<std::vector<std::string>>();
        REQUIRE(current.band.size() == current.total);
        { const std::scoped_lock lock(served.scans.mutex); served.scans.current = std::move(current); }
        CHECK(served.get("/api/v1/scan") == entry.at("body").get<std::string>());
    }
}

TEST_CASE("Every shared stop request has the exact authorization refusal or empty 204", "[delivery][api][contract]")
{
    const auto shared = cases();
    for (const auto& entry : shared.at("scanStops")) {
        INFO(entry.at("name").get<std::string>());
        Served served(entry.at("token").get<std::string>(), 1);
        const auto answer = httplib::Client("127.0.0.1", served.port)
            .Delete("/api/v1/scan", httplib::Headers{{"Authorization", entry.at("sent").get<std::string>()}});
        REQUIRE(answer);
        CHECK(answer->status == entry.at("status").get<int>());
        CHECK(answer->body == entry.at("body").get<std::string>());
        CHECK(served.scans.stopped.load() == entry.at("calls").get<unsigned>());
    }
}

TEST_CASE("Every refusal to scan of the shared cases carries its status and its code", "[delivery][api][contract]")
{
    const auto shared = cases();
    REQUIRE(shared.at("scanRefusals").size() >= 4);
    for (const auto& entry : shared.at("scanRefusals")) {
        INFO(entry.at("name").get<std::string>());
        Served served(entry.at("token").get<std::string>(), 1);
        if (!entry.at("refusal").is_null()) {
            const std::string code = entry.at("refusal");
            constexpr std::array refusals{ScanStartError::tuner_busy, ScanStartError::already_running,
                ScanStartError::generation_exhausted, ScanStartError::persistence_refused, ScanStartError::worker_unavailable};
            const auto found = std::ranges::find_if(refusals, [&](ScanStartError refusal) { return code_of(refusal) == code; });
            REQUIRE(found != refusals.end());
            { const std::scoped_lock lock(served.scans.mutex); served.scans.refusal = *found; }
        }

        const auto answer = httplib::Client("127.0.0.1", served.port)
            .Post("/api/v1/scan", httplib::Headers{{"Authorization", entry.at("sent").get<std::string>()}}, "", "application/json");

        REQUIRE(answer);
        CHECK(answer->status == entry.at("status").get<int>());
        CHECK(answer->body == entry.at("body").get<std::string>());
    }
}

TEST_CASE("Every request to scan a plan of the shared cases starts or refuses as stated", "[delivery][api][contract]")
{
    const auto shared = cases();
    REQUIRE(shared.at("scanPlans").size() >= 12);
    for (const auto& entry : shared.at("scanPlans")) {
        INFO(entry.at("name").get<std::string>());
        Served served(entry.at("token").get<std::string>(), 1, {},
            entry.at("offered").get<bool>() ? Served::Plans::named : Served::Plans::configured_only);
        if (!entry.at("refusal").is_null()) {
            const std::string code = entry.at("refusal");
            constexpr std::array refusals{ScanStartError::tuner_busy, ScanStartError::already_running,
                ScanStartError::generation_exhausted, ScanStartError::persistence_refused, ScanStartError::worker_unavailable};
            const auto found = std::ranges::find_if(refusals, [&](ScanStartError refusal) { return code_of(refusal) == code; });
            REQUIRE(found != refusals.end());
            { const std::scoped_lock lock(served.scans.mutex); served.scans.refusal = *found; }
        }

        const auto answer = httplib::Client("127.0.0.1", served.port)
            .Post("/api/v1/scan", httplib::Headers{{"Authorization", "Bearer 0123456789abcdef"}}, entry.at("request").get<std::string>(), "application/json");

        REQUIRE(answer);
        CHECK(answer->status == entry.at("status").get<int>());
        CHECK(answer->body == entry.at("body").get<std::string>());
        const auto& started = entry.at("started");
        CHECK(served.scans.started.load() == started.at("configured").get<unsigned>());
        CHECK(served.scans.planned.load() == started.at("plans").get<unsigned>());
        if (!started.at("plan").is_null()) {
            const std::scoped_lock lock(served.scans.mutex);
            const auto expected = served.plans.make(started.at("plan").get<std::string>());
            REQUIRE(expected);
            CHECK(served.scans.last_plan == *expected);
        }
    }
}

TEST_CASE("Every signal document of the shared cases is written byte for byte", "[delivery][api][contract]")
{
    const auto shared = cases();
    REQUIRE(shared.at("signal").size() >= 3);
    for (const auto& entry : shared.at("signal")) {
        INFO(entry.at("name").get<std::string>());
        const auto& tuners = entry.at("tuners");
        Served served("", tuners.size());
        for (std::size_t index = 0; index < tuners.size(); ++index) {
            if (tuners[index].at("open").get<bool>()) {
                served.signal.publish(index, SignalReading{tuners[index].at("locked"), measure_of(tuners[index].at("strength")),
                    measure_of(tuners[index].at("noiseRatio")), measure_of(tuners[index].at("quality"))});
            }
        }
        CHECK(served.get("/api/v1/signal") == entry.at("body").get<std::string>());
    }
}

TEST_CASE("Every device list and line-up of the shared cases is written byte for byte", "[delivery][api][contract]")
{
    const auto shared = cases();
    Served served("", 1);
    for (const auto& entry : shared.at("devices")) {
        INFO(entry.at("name").get<std::string>());
        std::vector<TunerDevice> present;
        for (const auto& device : entry.at("devices")) {
            const auto usb_id = [&device](std::string_view name) -> std::optional<std::uint16_t> {
                if (!device.contains(name) || device.at(name).is_null()) {
                    return std::nullopt;
                }
                return static_cast<std::uint16_t>(std::stoul(device.at(name).get<std::string>(), nullptr, 16));
            };
            present.push_back(TunerDevice{device.at("name"), device.at("detail"), device.at("systems").get<std::vector<std::string>>(),
                usb_id("vendorId"), usb_id("productId")});
        }
        { const std::scoped_lock lock(served.devices.mutex); served.devices.present = std::move(present); }
        CHECK(served.get("/api/v1/devices") == entry.at("body").get<std::string>());
    }
    for (const auto& entry : shared.at("lineup")) {
        INFO(entry.at("name").get<std::string>());
        std::vector<NumberedService> listed;
        for (const auto& channel : entry.at("channels")) {
            listed.push_back(NumberedService{ScannedService{channel.at("originalNetwork"), channel.at("transportStream"),
                qvn::domain::ServiceId(channel.at("service").get<std::uint16_t>()), std::nullopt, channel.at("name")}, channel.at("number")});
        }
        { const std::scoped_lock lock(served.lineup.mutex); served.lineup.listed = std::move(listed); }
        CHECK(served.get("/api/v1/lineup") == entry.at("body").get<std::string>());
    }
}

TEST_CASE("A throwing inventory is unavailable and an unknown origin never reports healthy", "[delivery][api][inventory]")
{
    Served served("", 1);
    { const std::scoped_lock lock(served.devices.mutex); served.devices.throws = true; }
    httplib::Client client("127.0.0.1", served.port);
    const auto devices = client.Get("/api/v1/devices");
    REQUIRE(devices);
    CHECK(devices->status == 503);
    CHECK(devices->body == R"({"code":"tuner.failed"})");
    served.lineup.state_as(static_cast<LineupOrigin>(-1));
    const auto health = client.Get("/api/v1/health");
    REQUIRE(health);
    CHECK(health->status == 503);
    CHECK(health->body == R"({"code":"lineup.unknown"})");
}
