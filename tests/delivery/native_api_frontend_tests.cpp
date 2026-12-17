#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <format>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "../support/eventually.hpp"
#include "application/silent_diagnostics.hpp"
#include "delivery/native_api_frontend.hpp"
#include "memory_logos.hpp"
#include "native_api_doubles.hpp"
#include "recording_diagnostics.hpp"
#include "settable_lineup.hpp"

using namespace std::chrono_literals;
using qvn::delivery::NativeApiFrontend;

namespace {

/// @brief The token the frontend is configured with.
constexpr const char* secret = "0123456789abcdef";

/// @brief Serves the native interface over fakes on a free port.
struct Served {
    /// @brief Starts the frontend.
    /// @param token The token it is configured with, or empty.
    /// @param diagnostics Takes the lines it writes.
    explicit Served(std::string token = secret,
        std::shared_ptr<qvn::application::Diagnostics> diagnostics = std::make_shared<qvn::application::SilentDiagnostics>())
        : api(guide, lineup, logos, scans, recordings, std::move(token), signal, devices, std::move(diagnostics), std::chrono::milliseconds(5))
    {
        port = api.start("127.0.0.1", 0).value();
    }

    /// @brief The guide the frontend reads.
    qvn::testing::SettableGuide guide;
    /// @brief The logos the frontend reads.
    qvn::application::LogoArchive logos = qvn::testing::memory_logos();
    /// @brief The line-up the frontend reads.
    qvn::testing::SettableLineup lineup;
    /// @brief The scans the frontend controls.
    qvn::testing::ScriptedScans scans;
    /// @brief The signal of two tuners.
    qvn::application::SignalBoard signal{2};
    /// @brief The devices the frontend lists.
    qvn::testing::SettableDevices devices;
    /// @brief The recording leases, disabled.
    qvn::application::DisabledRecordingLeases recordings;
    /// @brief The frontend under test.
    NativeApiFrontend api;
    /// @brief The port the frontend listens on.
    std::uint16_t port = 0;
};

} // namespace

TEST_CASE("The native interface serves the guide as it stands at each request", "[delivery][api]")
{
    Served served;
    qvn::testing::SettableGuide& guide = served.guide;
    httplib::Client client("127.0.0.1", served.port);

    const auto first = client.Get("/api/v1/guide.xml");
    { const std::scoped_lock lock(guide.mutex); guide.written = "<tv>caff\xC3\xA8</tv>"; }
    const auto second = client.Get("/api/v1/guide.xml");

    REQUIRE(first);
    REQUIRE(second);
    CHECK(first->status == 200);
    CHECK(first->body == "<tv/>");
    CHECK(first->get_header_value("Content-Type") == "application/xml; charset=utf-8");
    CHECK(second->body == "<tv>caff\xC3\xA8</tv>");
}

TEST_CASE("The native interface answers its health and nothing outside its version", "[delivery][api]")
{
    const Served served;
    httplib::Client client("127.0.0.1", served.port);

    const auto health = client.Get("/api/v1/health");
    REQUIRE(health);
    CHECK(health->body == std::format(R"({{"status":"ok","api":1,"lineup":"empty","version":"{}"}})", NativeApiFrontend::product_version));
    for (const char* path : {"/api/v2/guide.xml", "/guide.xml", "/api/v1/guide.xml/", "/api/v1/GUIDE.XML", "/discover.json"}) {
        const auto other = client.Get(path);
        REQUIRE(other);
        CHECK(other->status == 404);
    }
    const auto written = client.Post("/api/v1/guide.xml", "x", "text/plain");
    REQUIRE(written);
    CHECK(written->status == 404);
}

TEST_CASE("The line-up is listed with each channel's identity, and its names escaped", "[delivery][api]")
{
    Served served;
    qvn::domain::ServiceDetails described;
    described.kind = qvn::domain::ServiceKind::television;
    described.provider = "Rai \"S\"";
    described.scrambled = false;
    described.high_definition = true;
    {
        const std::scoped_lock lock(served.lineup.mutex);
        served.lineup.listed = {{{8572, 203, qvn::domain::ServiceId(1551), std::nullopt, "Rai \"1\"\n"}, 1},
            {{8572, 203, qvn::domain::ServiceId(1552), std::nullopt, "Rai 2", std::nullopt, std::move(described)}, 2}};
    }
    httplib::Client client("127.0.0.1", served.port);

    const auto listed = client.Get("/api/v1/lineup");
    { const std::scoped_lock lock(served.lineup.mutex); served.lineup.listed.clear(); }
    const auto empty = client.Get("/api/v1/lineup");

    REQUIRE(listed);
    CHECK(listed->body == R"([{"number":1,"name":"Rai \"1\"\u000a","originalNetwork":8572,"transportStream":203,"service":1551,"kind":"unclassified","provider":"","scrambled":null,"highDefinition":null,"logo":null},)"
        R"({"number":2,"name":"Rai 2","originalNetwork":8572,"transportStream":203,"service":1552,"kind":"television","provider":"Rai \"S\"","scrambled":false,"highDefinition":true,"logo":null}])");
    REQUIRE(empty);
    CHECK(empty->body == "[]");
}

TEST_CASE("A scan starts only for a request carrying the whole token", "[delivery][api]")
{
    Served served;
    httplib::Client client("127.0.0.1", served.port);
    const std::vector<std::string> wrong{"", secret, "Bearer", "Bearer 0123456789abcde", "Bearer 0123456789abcdeg",
        "Bearer 0123456789abcdef0", "bearer 0123456789abcdef", "Basic  0123456789abcdef"};

    for (const std::string& header : wrong) {
        const auto answer = client.Post("/api/v1/scan", httplib::Headers{{"Authorization", header}}, "", "application/json");
        INFO(header);
        REQUIRE(answer);
        CHECK(answer->status == 401);
        CHECK(answer->body == R"({"code":"token.invalid"})");
    }
    CHECK(served.scans.started == 0u);

    const auto answer = client.Post("/api/v1/scan", httplib::Headers{{"Authorization", std::string("Bearer ") + secret}}, "", "application/json");
    REQUIRE(answer);
    CHECK(answer->status == 202);
    CHECK(served.scans.started == 1u);
}

TEST_CASE("Without a token configured no request starts a scan, though its status is read", "[delivery][api]")
{
    Served served("");
    qvn::application::ScanStatus current{true, 1, 2, 38, qvn::application::ScanOutcome::completed};
    current.band = {{*qvn::domain::Frequency::from_hertz(546000000), 38}, {*qvn::domain::Frequency::from_hertz(554000000), std::nullopt}};
    current.preview = {"One"};
    current.generation = 7;
    { const std::scoped_lock lock(served.scans.mutex); served.scans.current = std::move(current); }
    httplib::Client client("127.0.0.1", served.port);

    const auto asked = client.Post("/api/v1/scan", httplib::Headers{{"Authorization", "Bearer x"}}, "", "application/json");
    const auto status = client.Get("/api/v1/scan");

    REQUIRE(asked);
    CHECK(asked->status == 403);
    CHECK(asked->body == R"({"code":"scan.disabled"})");
    CHECK(asked->get_header_value("Cache-Control") == "no-store");
    CHECK(served.scans.started == 0u);
    REQUIRE(status);
    CHECK(status->body == R"({"running":true,"asked":1,"total":2,"services":38,"outcome":"completed","resumedFrom":null,"issues":[],"band":[{"frequency":546000000,"channels":38},{"frequency":554000000,"channels":null}],"preview":["One"],"generation":7,"origin":"none","plan":null})");
}

TEST_CASE("A scan the device cannot start is a conflict naming why", "[delivery][api]")
{
    Served served;
    { const std::scoped_lock lock(served.scans.mutex); served.scans.refusal = qvn::application::ScanStartError::tuner_busy; }
    httplib::Client client("127.0.0.1", served.port);

    const auto answer = client.Post("/api/v1/scan", httplib::Headers{{"Authorization", std::string("Bearer ") + secret}}, "", "application/json");

    REQUIRE(answer);
    CHECK(answer->status == 409);
    CHECK(answer->body == R"({"code":"tuner.busy"})");
}

TEST_CASE("The signal names each tuner, closed or with what its driver states", "[delivery][api]")
{
    Served served;
    httplib::Client client("127.0.0.1", served.port);
    using qvn::application::SignalMeasure;
    using qvn::application::SignalUnit;

    const auto closed = client.Get("/api/v1/signal");
    served.signal.publish(1, {true, SignalMeasure{74, SignalUnit::percent}, SignalMeasure{-1500, SignalUnit::millidecibel}});
    served.signal.publish(0, {false, std::nullopt, SignalMeasure{9, SignalUnit::counter}});
    served.signal.publish(7, {true, std::nullopt, std::nullopt});
    const auto open = client.Get("/api/v1/signal");
    served.signal.clear(0);
    served.signal.clear(9);
    const auto cleared = client.Get("/api/v1/signal");

    REQUIRE(closed);
    CHECK(closed->body == R"([{"tuner":0,"open":false},{"tuner":1,"open":false}])");
    REQUIRE(open);
    CHECK(open->body
        == R"([{"tuner":0,"open":true,"locked":false,"strength":null,"noiseRatio":{"value":9,"unit":"counter"},"quality":null},)"
           R"({"tuner":1,"open":true,"locked":true,"strength":{"value":74,"unit":"percent"},"noiseRatio":{"value":-1500,"unit":"millidecibel"},"quality":null}])");
    REQUIRE(cleared);
    CHECK(cleared->body.starts_with(R"([{"tuner":0,"open":false},{"tuner":1,"open":true)"));
}

TEST_CASE("The signal document preserves valid fields when another measurement is unavailable or invalid", "[delivery][api]")
{
    using qvn::application::SignalMeasure;
    using qvn::application::SignalUnit;
    Served served;
    served.signal.publish(0, {true, SignalMeasure{101, SignalUnit::percent}, SignalMeasure{-1500, SignalUnit::millidecibel},
        SignalMeasure{12, SignalUnit::counter}});
    served.signal.publish(1, {false, SignalMeasure{0, SignalUnit::percent}, SignalMeasure{-1, SignalUnit::percent},
        SignalMeasure{100, SignalUnit::percent}});
    const auto answer = httplib::Client("127.0.0.1", served.port).Get("/api/v1/signal");
    REQUIRE(answer);
    CHECK(answer->status == 200);
    CHECK(answer->body == R"([{"tuner":0,"open":true,"locked":true,"strength":null,"noiseRatio":{"value":-1500,"unit":"millidecibel"},"quality":null},{"tuner":1,"open":true,"locked":false,"strength":{"value":0,"unit":"percent"},"noiseRatio":null,"quality":{"value":100,"unit":"percent"}}])");
}

TEST_CASE("A client asking for events is sent readings until it leaves, and the frontend then stops", "[delivery][api]")
{
    Served served;
    std::string received;
    {
        httplib::Client client("127.0.0.1", served.port);
        const auto answer = client.Get("/api/v1/signal", httplib::Headers{{"Accept", "text/event-stream"}},
            [&](const char* data, std::size_t length) {
                received.append(data, length);
                if (received.find("\n\n") != std::string::npos) {
                    served.signal.publish(0, {true, std::nullopt, std::nullopt});
                }
                return received.find(R"("locked":true)") == std::string::npos;
            });
        CHECK_FALSE(answer);
    }

    CHECK(received.starts_with("data: [{\"tuner\":0,\"open\":false}"));
    CHECK(received.find(R"("locked":true)") != std::string::npos);
    served.api.stop();
}

TEST_CASE("Stopping the frontend ends a signal stream still being read", "[delivery][api]")
{
    Served served;
    std::atomic<int> events{0};
    std::jthread reader([&] {
        httplib::Client client("127.0.0.1", served.port);
        client.Get("/api/v1/signal", httplib::Headers{{"Accept", "text/event-stream"}}, [&](const char*, std::size_t) {
            ++events;
            return true;
        });
    });
    REQUIRE(qvn::testing::eventually([&] { return events.load() > 0; }, 10s, 1ms));

    served.api.stop();
    reader.join();

    CHECK(events > 0);
}

namespace {

/// @brief Reads the signal stream of a frontend until told to leave, and notes what it was answered.
class StreamReader final {
public:
    /// @brief Starts reading the stream.
    /// @param port The port of the frontend.
    explicit StreamReader(std::uint16_t port)
        : thread_([this, port] {
              httplib::Client client("127.0.0.1", port);
              client.Get("/api/v1/signal", httplib::Headers{{"Accept", "text/event-stream"}}, [this](const char* data, std::size_t length) {
                  (std::string_view(data, length).starts_with("data: ") ? streaming_ : refused_) = true;
                  return !leave_.load();
              });
          })
    {
    }
    /// @brief Tells the reader to leave.
    ~StreamReader() { leave_ = true; }

    /// @brief Tells whether the stream was served.
    /// @return `true` if it was; otherwise `false`.
    [[nodiscard]] bool streaming() const noexcept { return streaming_; }
    /// @brief Tells whether the frontend answered, with the stream or with a refusal.
    /// @return `true` if it did; otherwise `false`.
    [[nodiscard]] bool answered() const noexcept { return streaming_ || refused_; }
    /// @brief Leaves the stream and waits for the reader to end.
    void leave() { leave_ = true; thread_.join(); }

private:
    /// @brief Whether the reader is to leave.
    std::atomic<bool> leave_{false};
    /// @brief Whether the stream was served.
    std::atomic<bool> streaming_{false};
    /// @brief Whether a refusal came instead.
    std::atomic<bool> refused_{false};
    /// @brief The thread that reads.
    std::jthread thread_;
};

/// @brief Waits for a reader to be answered, for as long as a loaded machine may take.
/// @param reader The reader.
/// @return `true` if it was answered in time; otherwise `false`.
bool answered_in_time(const StreamReader& reader)
{
    return qvn::testing::eventually([&] { return reader.answered(); }, 10s);
}

} // namespace

TEST_CASE("Signal streams are capped so they cannot take every worker, and a place frees when a reader leaves", "[delivery][api]")
{
    Served served;
    std::vector<std::unique_ptr<StreamReader>> readers;
    for (unsigned count = 0; count < NativeApiFrontend::most_signal_streams; ++count) {
        readers.push_back(std::make_unique<StreamReader>(served.port));
        REQUIRE(answered_in_time(*readers.back()));
        REQUIRE(readers.back()->streaming());
    }

    httplib::Client client("127.0.0.1", served.port);
    const auto refused = client.Get("/api/v1/signal", httplib::Headers{{"Accept", "text/event-stream"}});
    const auto health = client.Get("/api/v1/health");
    const auto plain = client.Get("/api/v1/signal");

    REQUIRE(refused);
    CHECK(refused->status == 503);
    CHECK(refused->body == R"({"code":"signal.busy"})");
    REQUIRE(health);
    CHECK(health->status == 200);
    REQUIRE(plain);
    CHECK(plain->status == 200);

    readers.front()->leave();
    // A place frees when the server notices the closed connection.
    const bool taken = qvn::testing::eventually([&] {
        auto next = std::make_unique<StreamReader>(served.port);
        REQUIRE(answered_in_time(*next));
        const bool streaming = next->streaming();
        readers.push_back(std::move(next));
        return streaming;
    }, 10s, 20ms);
    CHECK(taken);
}

TEST_CASE("The devices are listed with what they receive, as the machine has them at each request", "[delivery][api]")
{
    Served served;
    httplib::Client client("127.0.0.1", served.port);

    const auto none = client.Get("/api/v1/devices");
    { const std::scoped_lock lock(served.devices.mutex); served.devices.present = {{"Tuner \"A\"", "usb\\1", {"DVB-T", "DVB-T2"}}, {"B", "", {}}}; }
    const auto two = client.Get("/api/v1/devices");

    REQUIRE(none);
    CHECK(none->body == "[]");
    REQUIRE(two);
    CHECK(two->body == R"([{"name":"Tuner \"A\"","detail":"usb\\1","systems":["DVB-T","DVB-T2"],"vendorId":null,"productId":null,"state":"ready","connection":"unknown"},{"name":"B","detail":"","systems":[],"vendorId":null,"productId":null,"state":"ready","connection":"unknown"}])");
}

TEST_CASE("The HTTP frontend reports an internal provider failure without exposing its diagnostic text", "[delivery][api]")
{
    const auto diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();
    Served served(secret, diagnostics);
    { const std::scoped_lock lock(served.guide.mutex); served.guide.fail = true; }
    httplib::Client client("127.0.0.1", served.port);
    const auto failure = client.Get("/api/v1/guide.xml");
    REQUIRE(failure);
    CHECK(failure->status == 500);
    CHECK(failure->body == R"({"code":"frontend.failed"})");
    const auto lines = diagnostics->lines();
    REQUIRE(std::ranges::any_of(lines, [](const auto& line) { return line.message == "The native API request failed: fixture private diagnostic."; }));
    { const std::scoped_lock lock(served.guide.mutex); served.guide.fail = false; }
    const auto healthy = client.Get("/api/v1/guide.xml");
    REQUIRE(healthy);
    CHECK(healthy->status == 200);
    CHECK(healthy->body == "<tv/>");
}

TEST_CASE("A tuner inventory that throws is refused and the log line names its cause", "[delivery][api]")
{
    const auto diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();
    Served served(secret, diagnostics);
    { const std::scoped_lock lock(served.devices.mutex); served.devices.throws = true; }
    httplib::Client client("127.0.0.1", served.port);

    const auto failure = client.Get("/api/v1/devices");

    REQUIRE(failure);
    CHECK(failure->status == 503);
    CHECK(diagnostics->last_message("native.enumeration_failed") == "Tuner enumeration could not complete: fixture inventory failure.");
}

TEST_CASE("A native scan response is the same whether the port takes its lines or none", "[delivery][api]")
{
    Served served(secret, std::make_shared<qvn::application::SilentDiagnostics>());
    httplib::Client client("127.0.0.1", served.port);
    const auto guide = client.Get("/api/v1/guide.xml");
    REQUIRE(guide);
    CHECK(guide->status == 200);
    const auto refused = client.Post("/api/v1/scan", "", "application/json");
    REQUIRE(refused);
    CHECK(refused->status == 401);
    const auto accepted = client.Post("/api/v1/scan", httplib::Headers{{"Authorization", std::string("Bearer ") + secret}}, "", "application/json");
    REQUIRE(accepted);
    CHECK(accepted->status == 202);
    CHECK(served.scans.started == 1u);
}

TEST_CASE("An unavailable signal event provider ends only the affected HTTP response", "[delivery][api]")
{
    /// @brief A signal whose reading throws.
    class FailedSignal final : public qvn::application::SignalReadings {
    public:
        /// @inheritdoc
        std::size_t tuners() const noexcept override { return 1; }
        /// @inheritdoc
        std::optional<qvn::application::SignalReading> read(std::size_t) const override
        {
            throw std::runtime_error("Fixture signal unavailable");
        }
    } signal;
    qvn::testing::SettableGuide guide;
    qvn::application::LogoArchive logos = qvn::testing::memory_logos();
    qvn::testing::SettableLineup lineup;
    qvn::testing::ScriptedScans scans;
    qvn::testing::SettableDevices devices;
    qvn::application::DisabledRecordingLeases recordings;
    NativeApiFrontend api(guide, lineup, logos, scans, recordings, secret, signal, devices, std::make_shared<qvn::application::SilentDiagnostics>());
    const auto port = api.start("127.0.0.1", 0);
    REQUIRE(port);
    httplib::Client client("127.0.0.1", *port);
    CHECK_FALSE(client.Get("/api/v1/signal", httplib::Headers{{"Accept", "text/event-stream"}}));
    const auto healthy = client.Get("/api/v1/health");
    REQUIRE(healthy);
    CHECK(healthy->status == 200);
}

namespace {

/// @brief Serves one read route and one route that changes state.
class ProbeGroup final : public qvn::delivery::RouteGroup {
public:
    /// @inheritdoc
    void mount(httplib::Server& server, const qvn::delivery::BearerToken& token) override
    {
        server.Get("/api/v1/probe", [](const httplib::Request&, httplib::Response& response) { response.set_content("read", "text/plain"); });
        server.Post("/api/v1/probe", [&token](const httplib::Request& request, httplib::Response& response) {
            response.status = token.carried_by(request) ? httplib::StatusCode::NoContent_204 : httplib::StatusCode::Unauthorized_401;
        });
    }

    /// @inheritdoc
    std::optional<std::string_view> log_route(const httplib::Request& request) const override
    {
        return request.path == "/api/v1/probe" ? std::optional<std::string_view>("/api/v1/probe") : std::nullopt;
    }
};

} // namespace

TEST_CASE("A route group is served beside the native routes, asks for the token and is logged by its own name", "[delivery][api][group]")
{
    const auto diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();
    diagnostics->take_from(qvn::application::DiagnosticLevel::trace);
    qvn::testing::SettableGuide guide;
    qvn::application::LogoArchive logos = qvn::testing::memory_logos();
    qvn::testing::SettableLineup lineup;
    qvn::testing::ScriptedScans scans;
    qvn::application::SignalBoard signal{1};
    qvn::testing::SettableDevices devices;
    qvn::application::DisabledRecordingLeases recordings;
    NativeApiFrontend api(guide, lineup, logos, scans, recordings, secret, signal, devices, diagnostics, std::chrono::milliseconds(5), {},
        {std::make_shared<ProbeGroup>()});
    httplib::Client client("127.0.0.1", api.start("127.0.0.1", 0).value());

    const auto read = client.Get("/api/v1/probe");
    const auto refused = client.Post("/api/v1/probe");
    const auto twice = client.Post("/api/v1/probe", httplib::Headers{{"Authorization", std::string("Bearer ") + secret},
        {"Authorization", std::string("Bearer ") + secret}}, "", "text/plain");
    const auto changed = client.Post("/api/v1/probe", httplib::Headers{{"Authorization", std::string("Bearer ") + secret}}, "", "text/plain");
    const auto health = client.Get("/api/v1/health");
    api.stop();

    REQUIRE(read);
    CHECK(read->body == "read");
    REQUIRE(refused);
    CHECK(refused->status == 401);
    REQUIRE(twice);
    CHECK(twice->status == 401);
    REQUIRE(changed);
    CHECK(changed->status == 204);
    REQUIRE(health);
    CHECK(health->status == 200);
    const auto written = diagnostics->lines();
    CHECK(std::ranges::any_of(written, [](const auto& line) { return line.message.find("/api/v1/probe") != std::string::npos; }));
    CHECK(std::ranges::none_of(written, [](const auto& line) { return line.message.find("<unmatched>") != std::string::npos; }));
}

TEST_CASE("A null route group is refused when the frontend is made", "[delivery][api][group]")
{
    qvn::testing::SettableGuide guide;
    qvn::application::LogoArchive logos = qvn::testing::memory_logos();
    qvn::testing::SettableLineup lineup;
    qvn::testing::ScriptedScans scans;
    qvn::application::SignalBoard signal{1};
    qvn::testing::SettableDevices devices;
    qvn::application::DisabledRecordingLeases recordings;

    CHECK_THROWS_AS(NativeApiFrontend(guide, lineup, logos, scans, recordings, secret, signal, devices, std::make_shared<qvn::application::SilentDiagnostics>(),
        std::chrono::milliseconds(5), {}, {nullptr}), std::invalid_argument);
}

TEST_CASE("A token that was never configured is carried by no request", "[delivery][api][group]")
{
    httplib::Request request;
    request.headers.emplace("Authorization", "Bearer ");

    CHECK_FALSE(qvn::delivery::BearerToken("").configured());
    CHECK_FALSE(qvn::delivery::BearerToken("").carried_by(request));
    CHECK(qvn::delivery::BearerToken(secret).configured());
    CHECK_FALSE(qvn::delivery::BearerToken(secret).carried_by(request));
}