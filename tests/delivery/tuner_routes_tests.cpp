#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <fstream>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

#include "application/silent_diagnostics.hpp"
#include "delivery/native_api_frontend.hpp"
#include "delivery/probe_routes.hpp"
#include "delivery/tuner_routes.hpp"
#include "memory_logos.hpp"
#include "native_api_doubles.hpp"
#include "settable_lineup.hpp"

using namespace qvn::application;
using qvn::delivery::NativeApiFrontend;

namespace {

/// @brief Reads the shared cases.
/// @return The document.
nlohmann::json cases()
{
    std::ifstream file(QVN_CONTRACT_DIR "/tunerCases.json");
    return nlohmann::json::parse(file);
}

/// @brief The token the frontend is configured with.
constexpr const char* secret = "0123456789abcdef";

/// @brief Gives the usage a case sets.
class FixedUsage final : public TunerUsageSource {
public:
    /// @inheritdoc
    [[nodiscard]] std::vector<TunerUsage> read() const override { return values; }
    /// @brief The usage given, one for each tuner.
    std::vector<TunerUsage> values;
};

/// @brief Answers the starts as a case sets and counts what was asked.
class ScriptedProbe final : public ProbeControl {
public:
    /// @inheritdoc
    std::expected<std::size_t, ProbeRefusal> start(std::shared_ptr<const qvn::domain::Multiplex> carrier) override
    {
        ++starts;
        if (carrier) { last_hertz = carrier->frequency().hertz(); }
        if (refusal) { return std::unexpected(*refusal); }
        return std::size_t{0};
    }
    /// @inheritdoc
    void stop() noexcept override { ++stops; }

    /// @brief The refusal every start gives, when set.
    std::optional<ProbeRefusal> refusal;
    /// @brief How many starts were asked.
    std::atomic<int> starts{0};
    /// @brief How many stops were asked.
    std::atomic<int> stops{0};
    /// @brief The frequency of the carrier of the last start.
    std::atomic<std::uint64_t> last_hertz{0};
};

/// @brief Reads the use of a tuner from its code.
/// @param code The code.
/// @return The use.
/// @exception std::invalid_argument When the code names no use.
TunerUseKind use_named(const std::string& code)
{
    constexpr std::array<std::string_view, 6> names{"free", "viewing", "recording", "scanning", "refreshing", "probing"};
    for (std::size_t index = 0; index < names.size(); ++index) {
        if (names[index] == code) { return static_cast<TunerUseKind>(index); }
    }
    throw std::invalid_argument("the cases name a use this build does not know: " + code);
}

/// @brief Serves one interface with tuner and probe groups over a case.
struct Served {
    /// @brief Starts the interface.
    /// @param token The token it is configured with, or empty.
    explicit Served(std::string token = secret)
        : signal(1), api(guide, lineup, logos, qvn::delivery::ScanDesk(scans), recordings, std::move(token), signal, devices,
              std::make_shared<SilentDiagnostics>(), NativeApiFrontend::default_signal_pace, {},
              NativeApiFrontend::RouteGroups{std::make_shared<qvn::delivery::TunerRoutes>(usage, std::make_shared<SilentDiagnostics>()),
                  std::make_shared<qvn::delivery::ProbeRoutes>(probe, std::make_shared<SilentDiagnostics>())})
    {
        port = api.start("127.0.0.1", 0).value();
    }

    /// @brief Sends a request to the interface.
    /// @param method GET, POST or DELETE.
    /// @param path The path and query.
    /// @param body The body of a POST.
    /// @param authorization The authorization header, or empty for none.
    /// @return The answer.
    httplib::Result send(const std::string& method, const std::string& path, const std::string& body, const std::string& authorization)
    {
        httplib::Client client("127.0.0.1", port);
        httplib::Headers headers;
        if (!authorization.empty()) { headers.emplace("Authorization", authorization); }
        if (method == "GET") { return client.Get(path, headers); }
        if (method == "POST") { return client.Post(path, headers, body, "application/json"); }
        return client.Delete(path, headers);
    }

    /// @brief The guide the interface reads.
    qvn::testing::SettableGuide guide;
    /// @brief The line-up the interface reads.
    qvn::testing::SettableLineup lineup;
    /// @brief The scans the interface controls.
    qvn::testing::ScriptedScans scans;
    /// @brief The devices the interface lists.
    qvn::testing::SettableDevices devices;
    /// @brief The logos the interface reads.
    LogoArchive logos = qvn::testing::memory_logos();
    /// @brief The recording leases, disabled.
    DisabledRecordingLeases recordings;
    /// @brief The signal the interface reads.
    SignalBoard signal;
    /// @brief The usage of the tuners.
    FixedUsage usage;
    /// @brief The probe the interface controls.
    ScriptedProbe probe;
    /// @brief The interface under test.
    NativeApiFrontend api;
    /// @brief The port the interface listens on.
    std::uint16_t port = 0;
};

/// @brief Makes the authorization header that carries a token.
/// @param token The token.
/// @return The header value.
std::string bearer(const std::string& token) { return "Bearer " + token; }

} // namespace

TEST_CASE("Every tuner document of the shared cases is written byte for byte", "[delivery][tuners][contract]")
{
    for (const auto& entry : cases().at("tuners")) {
        INFO(entry.at("name").get<std::string>());
        Served served;
        for (const auto& tuner : entry.at("tuners")) {
            TunerUsage usage;
            usage.index = tuner.at("index");
            if (!tuner.at("device").is_null()) { usage.device = tuner.at("device").get<std::size_t>(); }
            usage.use = use_named(tuner.at("state"));
            if (!tuner.at("channel").is_null()) { usage.channel = tuner.at("channel").get<std::uint32_t>(); }
            usage.viewers = tuner.at("viewers");
            usage.leases = tuner.at("leases");
            usage.counts = StreamCounts{tuner.at("bytes"), tuner.at("continuityErrors"), tuner.at("flaggedPackets")};
            served.usage.values.push_back(usage);
        }
        const auto answer = served.send("GET", "/api/v1/tuners", "", bearer(secret));
        REQUIRE(answer);
        CHECK(answer->status == 200);
        CHECK(answer->body == entry.at("body").get<std::string>());
    }
}

TEST_CASE("The tuners are refused without the token, with a wrong one and on a host that has none", "[delivery][tuners][contract]")
{
    for (const auto& entry : cases().at("tunersAccess")) {
        INFO(entry.at("name").get<std::string>());
        Served served(entry.value("configuredToken", std::string(secret)));
        const std::string sent = entry.value("sent", std::string());
        const auto answer = served.send("GET", entry.at("path"), "", sent);
        REQUIRE(answer);
        CHECK(answer->status == entry.at("status").get<int>());
        CHECK(answer->body == entry.at("body").get<std::string>());
    }
}

TEST_CASE("Every request of the probe cases has the status and the body stated, and starts and stops what it should", "[delivery][probe][contract]")
{
    const auto shared = cases();
    Served served;
    for (const auto& entry : shared.at("probe")) {
        INFO(entry.at("name").get<std::string>());
        served.probe.refusal.reset();
        if (entry.contains("refusal")) { served.probe.refusal = ProbeRefusal::tuner_busy; }
        const int starts = served.probe.starts.load();
        const int stops = served.probe.stops.load();
        const std::string authorization = entry.at("authorized").get<bool>() ? bearer(secret) : std::string();
        const auto answer = served.send(entry.at("method"), entry.at("path"), entry.value("requestBody", std::string()), authorization);
        REQUIRE(answer);
        CHECK(answer->status == entry.at("status").get<int>());
        CHECK(answer->body == entry.at("body").get<std::string>());
        if (entry.at("status") == 401 || entry.at("status") == 400) {
            CHECK(served.probe.starts.load() == starts);
            CHECK(served.probe.stops.load() == stops);
        }
    }
}

TEST_CASE("A probe route on a host with no token refuses without touching the probe", "[delivery][probe][contract]")
{
    Served served("");
    for (const auto& entry : cases().at("probeDisabled")) {
        const auto answer = served.send(entry.at("method"), entry.at("path"), entry.value("requestBody", std::string()), bearer(secret));
        REQUIRE(answer);
        CHECK(answer->status == entry.at("status").get<int>());
        CHECK(answer->body == entry.at("body").get<std::string>());
    }
    CHECK(served.probe.starts.load() == 0);
    CHECK(served.probe.stops.load() == 0);
}

TEST_CASE("A probe starts on the carrier of the grammar and a malformed body starts nothing", "[delivery][probe]")
{
    Served served;
    const auto accepted = served.send("POST", "/api/v1/signal/probe", R"({"carrier":"546000000","extra":1})", bearer(secret));
    REQUIRE(accepted);
    CHECK(accepted->status == 202);
    CHECK(served.probe.last_hertz.load() == 546'000'000);
    for (const char* body : {"", "null", "{}", R"({"carrier":null})", R"({"carrier":["546000000"]})", "{\"carrier\":", "[]"}) {
        INFO(body);
        const int before = served.probe.starts.load();
        const auto answer = served.send("POST", "/api/v1/signal/probe", body, bearer(secret));
        REQUIRE(answer);
        CHECK(answer->status == 400);
        CHECK(answer->body == R"({"code":"probe.invalid"})");
        CHECK(served.probe.starts.load() == before);
    }
}

TEST_CASE("A thread the system refused is a 503 of the tuner and a busy tuner a 409", "[delivery][probe]")
{
    Served served;
    served.probe.refusal = ProbeRefusal::thread_unavailable;
    const auto thread = served.send("POST", "/api/v1/signal/probe", R"({"carrier":"546000000"})", bearer(secret));
    REQUIRE(thread);
    CHECK(thread->status == 503);
    CHECK(thread->body == R"({"code":"tuner.failed"})");
    served.probe.refusal = ProbeRefusal::tuner_busy;
    const auto busy = served.send("POST", "/api/v1/signal/probe", R"({"carrier":"546000000"})", bearer(secret));
    REQUIRE(busy);
    CHECK(busy->status == 409);
}

TEST_CASE("Stopping the probe is 204 each time and reaches the probe each time", "[delivery][probe]")
{
    Served served;
    for (int round = 1; round <= 3; ++round) {
        const auto answer = served.send("DELETE", "/api/v1/signal/probe", "", bearer(secret));
        REQUIRE(answer);
        CHECK(answer->status == 204);
        CHECK(served.probe.stops.load() == round);
    }
}
