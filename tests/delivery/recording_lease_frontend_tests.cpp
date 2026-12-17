#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <expected>
#include <fstream>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

#include "../support/eventually.hpp"
#include "delivery/hdhomerun_frontend.hpp"
#include "delivery/native_api_frontend.hpp"
#include "delivery/recording_lease_documents.hpp"
#include "delivery/system_recording_lease_ids.hpp"
#include "loopback_http_peer.hpp"
#include "memory_logos.hpp"
#include "recording_diagnostics.hpp"

using namespace qvn::application;
using namespace qvn::delivery;
using namespace std::chrono_literals;

namespace {

/// @brief The identifier of the lease the fake hands out.
constexpr std::string_view fixed_id = "0123456789abcdef0123456789abcdef";
/// @brief The token the frontends are configured with.
constexpr std::string_view token = "0123456789abcdef";

/// @brief A guide of nothing.
class Guide final : public GuideSource {
public:
    /// @inheritdoc
    std::string document() const override { return "<tv/>"; }
};

/// @brief An empty line-up.
class Lineup final : public LineupSource {
public:
    /// @inheritdoc
    std::vector<NumberedService> services() const override { return {}; }
    /// @inheritdoc
    LineupOrigin origin() const override { return LineupOrigin::empty; }
};

/// @brief A scan control that starts nothing and reports a scan that never ran.
class Scans final : public ScanControl {
public:
    /// @inheritdoc
    std::expected<void, ScanStartError> start() override { return {}; }
    /// @inheritdoc
    void request_stop() noexcept override {}
    /// @inheritdoc
    ScanStatus status() const override { return {}; }
};

/// @brief An inventory of no device.
class Devices final : public DeviceInventory {
public:
    /// @inheritdoc
    std::expected<std::vector<TunerDevice>, qvn::application::TunerError> list() const override { return {}; }
};

/// @brief A stream of one packet and then the end of the source.
class Packet final : public ChannelStream {
public:
    /// @inheritdoc
    std::expected<std::vector<std::uint8_t>, StreamEnd> read(std::chrono::milliseconds) override
    {
        if (sent_) {
            return std::unexpected(StreamEnd::source_ended);
        }
        sent_ = true;
        return std::vector<std::uint8_t>(188, 0x47);
    }

private:
    /// @brief Whether the packet was given.
    bool sent_ = false;
};

/// @brief A stream that gives a burst of packets at every read, and counts itself while it lives.
class BurstPacket final : public ChannelStream {
public:
    /// @brief Makes a stream and counts it.
    /// @param active Counts the streams alive.
    explicit BurstPacket(std::atomic<unsigned>& active) : active_(active) { ++active_; }
    /// @brief Stops counting the stream.
    ~BurstPacket() override { --active_; }
    /// @inheritdoc
    std::expected<std::vector<std::uint8_t>, StreamEnd> read(std::chrono::milliseconds) override
    {
        return std::vector<std::uint8_t>(188 * 256, 0x47);
    }

private:
    /// @brief Counts the streams alive.
    std::atomic<unsigned>& active_;
};

/// @brief Opens the streams of viewers and remembers what they asked.
class Viewers final : public ChannelStreams {
public:
    /// @inheritdoc
    std::expected<std::unique_ptr<ChannelStream>, ChannelOpenError> open(std::uint32_t) override
    {
        ++opened;
        if (burst) {
            return std::make_unique<BurstPacket>(active);
        }
        return std::make_unique<Packet>();
    }
    /// @inheritdoc
    std::expected<std::unique_ptr<ChannelStream>, ChannelOpenError> open_selected(std::uint32_t number, const ComponentPicks& picks) override
    {
        {
            const std::scoped_lock lock(picks_mutex);
            picked = picks.text();
        }
        return open(number);
    }

    /// @brief Gets the components the last opening asked for.
    /// @return The text of the picks.
    [[nodiscard]] std::string picks_text() const
    {
        const std::scoped_lock lock(picks_mutex);
        return picked;
    }
    /// @brief Forgets what the cases before opened and picked.
    void reset()
    {
        {
            const std::scoped_lock lock(picks_mutex);
            picked.clear();
        }
        opened = 0;
        burst = false;
    }

    /// @brief How many streams were opened.
    std::atomic<unsigned> opened{0};
    /// @brief How many burst streams are alive.
    std::atomic<unsigned> active{0};
    /// @brief Makes the streams burst streams.
    std::atomic<bool> burst{false};

private:
    /// @brief Guards the picks.
    mutable std::mutex picks_mutex;
    /// @brief The components the last opening asked for.
    std::string picked;
};

/// @brief Holds at most one recording lease, which opens streams of one packet.
class Recordings final : public RecordingLeases {
public:
    /// @inheritdoc
    bool available() const noexcept override { return true; }
    /// @inheritdoc
    std::expected<RecordingLease, ChannelOpenError> take(std::uint32_t channel) override
    {
        const std::scoped_lock lock(mutex_);
        if (channel != 1 && channel != 2) {
            return std::unexpected(ChannelOpenError::unknown_channel);
        }
        if (take_gone) { return std::unexpected(ChannelOpenError::tuner_gone); }
        if (held) {
            return std::unexpected(ChannelOpenError::tuner_busy);
        }
        held = RecordingLease{std::string(fixed_id), channel, 0};
        return *held;
    }
    /// @inheritdoc
    std::expected<void, ChannelOpenError> release(std::string_view id) override
    {
        const std::scoped_lock lock(mutex_);
        if (fail_release) { return std::unexpected(ChannelOpenError::failed); }
        if (!held || held->id != id) {
            return std::unexpected(ChannelOpenError::lease_unknown);
        }
        held.reset();
        return {};
    }
    /// @inheritdoc
    std::vector<RecordingLease> list() override { const std::scoped_lock lock(mutex_); return held ? std::vector<RecordingLease>{*held} : std::vector<RecordingLease>{}; }
    /// @inheritdoc
    std::expected<std::unique_ptr<ChannelStream>, ChannelOpenError> open_selected(std::uint32_t channel, std::string_view id, const ComponentPicks& picks) override
    {
        {
            const std::scoped_lock lock(mutex_);
            picked = picks.text();
        }
        return open(channel, id);
    }
    /// @brief Gets the components the last opening asked for.
    /// @return The text of the picks.
    [[nodiscard]] std::string picks_text()
    {
        const std::scoped_lock lock(mutex_);
        return picked;
    }

    /// @inheritdoc
    std::expected<std::unique_ptr<ChannelStream>, ChannelOpenError> open(std::uint32_t channel, std::string_view id) override
    {
        const std::scoped_lock lock(mutex_);
        if (!held || held->id != id) {
            return std::unexpected(ChannelOpenError::lease_unknown);
        }
        if (held->channel != channel) {
            return std::unexpected(ChannelOpenError::lease_channel_mismatch);
        }
        ++opened;
        return std::make_unique<Packet>();
    }
    /// @brief Gives back the lease held and forgets what the cases before opened, picked and made fail.
    void reset()
    {
        const std::scoped_lock lock(mutex_);
        held.reset();
        picked.clear();
        opened = 0;
        fail_release = false;
        take_gone = false;
    }

    /// @brief How many streams of a lease were opened.
    std::atomic<unsigned> opened{0};
    /// @brief Makes every release fail.
    std::atomic<bool> fail_release{false};
    /// @brief Makes every take refuse as a tuner that was removed.
    std::atomic<bool> take_gone{false};

private:
    /// @brief Guards the lease and the picks.
    std::mutex mutex_;
    /// @brief The lease held, if any.
    std::optional<RecordingLease> held;
    /// @brief The components the last opening asked for.
    std::string picked;
};

/// @brief Holds both frontends over the fakes, started on free ports.
struct Rig {
    /// @brief Starts the frontends.
    /// @param secret The token they are configured with, or empty.
    /// @param times The times of their connections.
    explicit Rig(std::string secret, FrontendTimes times = {})
        : api(guide, lineup, logos, scans, recordings, std::move(secret), signal, devices, diagnostics),
          hdhr(DeviceIdentity{"10AB12CD","Quven tuner","",1}, lineup, viewers, recordings, scans, diagnostics)
    {
        api.set_times(times);
        hdhr.set_times(times);
        diagnostics->take_from(qvn::application::DiagnosticLevel::debug);
        api_port = api.start("127.0.0.1", 0).value();
        hdhr_port = hdhr.start("127.0.0.1", 0).value();
    }

    /// @brief Keeps the lines the frontends write.
    std::shared_ptr<qvn::testing::RecordingDiagnostics> diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();

    /// @brief Makes the rig as new: no lease held, no counter moved and no line written.
    void reset()
    {
        recordings.reset();
        viewers.reset();
        diagnostics->clear();
    }

    /// @brief Gets the message of every line written, one on each line of the text.
    [[nodiscard]] std::string output() const
    {
        std::string text;
        for (const auto& line : diagnostics->lines()) { text += line.message + "\n"; }
        return text;
    }

    /// @brief The guide the native frontend reads.
    Guide guide;
    /// @brief The line-up both frontends read.
    Lineup lineup;
    /// @brief The logos the native frontend reads.
    qvn::application::LogoArchive logos = qvn::testing::memory_logos();
    /// @brief The scans the frontends control.
    Scans scans;
    /// @brief The signal the native frontend reads.
    SignalBoard signal{1};
    /// @brief The devices the native frontend lists.
    Devices devices;
    /// @brief The viewers the HDHomeRun frontend serves.
    Viewers viewers;
    /// @brief The recording leases both frontends serve.
    Recordings recordings;
    /// @brief The native frontend.
    NativeApiFrontend api;
    /// @brief The HDHomeRun frontend.
    HdHomeRunFrontend hdhr;
    /// @brief The port of the native frontend.
    std::uint16_t api_port{};
    /// @brief The port of the HDHomeRun frontend.
    std::uint16_t hdhr_port{};
};

/// @brief Gets the rig of the cases that keep the default token and times, made once for a process and as new for each.
/// @return The rig; the cases that stop its servers or change its token or times make their own.
Rig& fresh()
{
    static Rig shared{std::string(token)};
    shared.reset();
    return shared;
}

/// @brief Reads the shared cases.
/// @return The document.
nlohmann::json contract()
{
    std::ifstream file(QVN_CONTRACT_DIR "/recordingLeaseCases.json");
    return nlohmann::json::parse(file);
}

/// @brief Sends the request of a case and checks the status and the body of the answer.
/// @param rig The rig.
/// @param test The case.
void check_case(Rig& rig, const nlohmann::json& test)
{
    const auto port = test.value("endpoint", "native") == "hdhomerun" ? rig.hdhr_port : rig.api_port;
    const auto path = test["path"].get<std::string>();
    const auto method = test["method"].get<std::string>();
    const auto status = test["status"].get<int>();
    const auto body = test["body"].get<std::string>();
    httplib::Headers headers;
    if (test.value("authorized", false)) {
        headers.emplace("Authorization", "Bearer " + std::string(token));
    }
    httplib::Client client("127.0.0.1", port);
    if (method == "POST") {
        const auto answer = client.Post(path, headers, test.value("requestBody", ""), "application/json");
        REQUIRE(answer);
        CHECK(answer->status == status);
        CHECK(answer->body == body);
    } else if (method == "DELETE") {
        const auto answer = client.Delete(path, headers);
        REQUIRE(answer);
        CHECK(answer->status == status);
        CHECK(answer->body == body);
    } else {
        const auto answer = client.Get(path, headers);
        REQUIRE(answer);
        CHECK(answer->status == status);
        CHECK(answer->body == body);
    }
}

} // namespace

TEST_CASE("Recording lease HTTP documents follow the shared contract and never log a lease id")
{
    Rig rig{std::string(token)};
    const auto cases = contract();
    for (const auto& test : cases["cases"]) {
        INFO(test["name"].get<std::string>());
        check_case(rig, test);
    }
    rig.api.stop();
    rig.hdhr.stop();
    CHECK(rig.output().find(fixed_id) == std::string::npos);
    CHECK(rig.recordings.list().empty());
    CHECK(rig.viewers.opened == 0);
}

TEST_CASE("Recording lease routes are disabled without a configured token")
{
    Rig rig{""};
    const auto cases = contract();
    for (const auto& test : cases["disabled"]) {
        check_case(rig, test);
    }
    CHECK(rig.recordings.list().empty());
}

TEST_CASE("Recording claim parsing refuses duplicate fields, fractions, overflows and extra values")
{
    const RecordingLeaseDocuments documents;
    for (const std::string_view body : {"{}", "[]", "{\"channel\":1.5}", "{\"channel\":\"1\"}",
             "{\"channel\":1,\"channel\":2}", "{\"channel\":1,\"x\":0}", "{\"channel\":4294967296}",
             "{\"channel\":0}", "{\"channel\":1}x"}) {
        INFO(body);
        CHECK_FALSE(documents.channel(body));
    }
    CHECK(documents.channel("{\"channel\":4294967295}") == 4294967295u);
}

TEST_CASE("A lease stream uses the recording role, never falls back to the viewer role")
{
    auto& rig = fresh();
    REQUIRE(rig.recordings.take(1));
    httplib::Client client("127.0.0.1", rig.hdhr_port);
    const auto duplicate = client.Get("/auto/v1?lease=" + std::string(fixed_id) + "&lease=" + std::string(fixed_id));
    REQUIRE(duplicate);
    CHECK(duplicate->status == 404);
    const auto conflicting = client.Get("/auto/v1?lease=" + std::string(fixed_id) + "&lease=other");
    REQUIRE(conflicting);
    CHECK(conflicting->status == 404);
    const auto empty = client.Get("/auto/v1?lease=");
    REQUIRE(empty);
    CHECK(empty->status == 404);
    const auto received = client.Get("/auto/v1?lease=" + std::string(fixed_id));
    REQUIRE(received);
    CHECK(received->status == 200);
    CHECK(received->get_header_value("Content-Type") == "video/mp2t");
    CHECK(received->body == std::string(188, 0x47));
    CHECK(rig.recordings.opened == 1);
    CHECK(rig.viewers.opened == 0);
}

TEST_CASE("The system recording id source supplies independent 128-bit values")
{
    SystemRecordingLeaseIds ids;
    std::set<std::array<std::uint8_t,16>> seen;
    for (int index = 0; index < 32; ++index) {
        const auto next = ids.next();
        REQUIRE(next);
        CHECK(seen.insert(*next).second);
    }
}

TEST_CASE("Both local HTTP frontends reject a request outside their size and syntax bounds", "[delivery][hostile]")
{
    auto& rig = fresh();
    for (const auto port : {rig.api_port, rig.hdhr_port}) {
        {
            qvn::testing::LoopbackHttpPeer peer(port);
            REQUIRE(peer.connected());
            REQUIRE(peer.send("GET /" + std::string(9000, 'x') + " HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n"));
            const auto answer = peer.read(3s);
            CHECK(answer.find("HTTP/1.1 4") != std::string::npos);
        }
        {
            qvn::testing::LoopbackHttpPeer peer(port);
            REQUIRE(peer.connected());
            REQUIRE(peer.send("GET  /api/v1/health HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n"));
            const auto answer = peer.read(3s);
            CHECK(answer.find("HTTP/1.1 400") != std::string::npos);
        }
    }
    httplib::Client api("127.0.0.1", rig.api_port);
    const auto oversized = api.Post("/api/v1/recordings/leases",
        httplib::Headers{{"Authorization", "Bearer " + std::string(token)}},
        std::string(HttpDeliveryFrontend::largest_body + 1, 'x'), "application/json");
    REQUIRE(oversized);
    CHECK(oversized->status == 413);
    CHECK(rig.recordings.list().empty());
}

TEST_CASE("An incomplete local HTTP request cannot keep a worker for longer than its read bound", "[delivery][hostile]")
{
    Rig rig{std::string(token), FrontendTimes{150ms, 10000ms, 2000ms}};
    qvn::testing::LoopbackHttpPeer partial(rig.api_port);
    REQUIRE(partial.connected());
    REQUIRE(partial.send("POST /api/v1/recordings/leases HTTP/1.1\r\nHost: localhost\r\nAuthorization: Bearer " +
        std::string(token) + "\r\nContent-Length: 13\r\nContent-Type: application/json\r\n\r\n{"));
    const auto answer = partial.read(1s);
    CHECK(partial.closed());
    CHECK(answer.find("201 Created") == std::string::npos);
    CHECK(rig.recordings.list().empty());

    qvn::testing::LoopbackHttpPeer header(rig.hdhr_port);
    REQUIRE(header.connected());
    REQUIRE(header.send("GET /discover.json HTTP/1.1\r\nHost: local"));
    const auto refused = header.read(1s);
    CHECK(header.closed());
    CHECK(refused.find("200 OK") == std::string::npos);
}

TEST_CASE("Both local HTTP frontends preserve response order for two pipelined requests", "[delivery][hostile]")
{
    auto& rig = fresh();
    for (const auto& [port, first, second] : {std::tuple{rig.api_port, "/api/v1/health", "/api/v1/lineup"},
             std::tuple{rig.hdhr_port, "/discover.json", "/lineup.json"}}) {
        qvn::testing::LoopbackHttpPeer peer(port);
        REQUIRE(peer.connected());
        REQUIRE(peer.send("GET " + std::string(first) + " HTTP/1.1\r\nHost: localhost\r\nConnection: keep-alive\r\n\r\nGET " +
            std::string(second) + " HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n"));
        const auto answer = peer.read(3s);
        const auto initial = answer.find("HTTP/1.1 200");
        REQUIRE(initial != std::string::npos);
        CHECK(answer.find("HTTP/1.1 200", initial + 1) != std::string::npos);
        CHECK(answer.ends_with("[]"));
    }
}

TEST_CASE("HDHomeRun rejects ambiguous or malformed Host authorities", "[delivery][hostile]")
{
    auto& rig = fresh();
    httplib::Client client("127.0.0.1", rig.hdhr_port);
    for (const char* host : {"host:zero", "host:65536", "[::1", "host:", "bad..host", "a:b:c"}) {
        const auto answer = client.Get("/discover.json", httplib::Headers{{"Host", host}});
        REQUIRE(answer);
        CHECK(answer->status == 400);
    }
    qvn::testing::LoopbackHttpPeer duplicate(rig.hdhr_port);
    REQUIRE(duplicate.connected());
    REQUIRE(duplicate.send("GET /discover.json HTTP/1.1\r\nHost: localhost\r\nHost: other\r\nConnection: close\r\n\r\n"));
    CHECK(duplicate.read(3s).find("HTTP/1.1 400") != std::string::npos);
}

TEST_CASE("An unrecognized HTTP path is never copied verbatim into the log", "[delivery][hostile]")
{
    Rig rig{std::string(token)};
    const auto response = httplib::Client("127.0.0.1", rig.api_port).Get("/private-placeholder");
    REQUIRE(response);
    CHECK(response->status == 404);
    rig.api.stop();
    rig.hdhr.stop();
    CHECK(rig.output().find("private-placeholder") == std::string::npos);
}

TEST_CASE("An HDHomeRun stream stays alive through a pause shorter than the write deadline in a local reader", "[delivery][hostile]")
{
    Rig rig{std::string(token), FrontendTimes{2000ms, 3000ms, 2000ms}};
    rig.viewers.burst = true;
    {
        qvn::testing::LoopbackHttpPeer peer(rig.hdhr_port, 4096);
        REQUIRE(peer.connected());
        REQUIRE(peer.send("GET /auto/v1 HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n"));
        REQUIRE(qvn::testing::eventually([&] { return rig.viewers.active == 1; }, 10s));
        // A tenth of the deadline idle must not end it.
        CHECK_FALSE(qvn::testing::eventually([&] { return rig.viewers.active != 1; }, 300ms));
        const auto answer = peer.read(1s);
        CHECK(answer.find("HTTP/1.1 200") != std::string::npos);
        CHECK(answer.size() > 188);
    }
    CHECK(qvn::testing::eventually([&] { return rig.viewers.active == 0; }, 10s));
}

TEST_CASE("A local stream reader that never resumes releases its handler within the write deadline", "[delivery][hostile]")
{
    Rig rig{std::string(token), FrontendTimes{2000ms, 300ms, 2000ms}};
    rig.viewers.burst = true;
    qvn::testing::LoopbackHttpPeer peer(rig.hdhr_port, 4096);
    REQUIRE(peer.connected());
    REQUIRE(peer.send("GET /auto/v1 HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n"));
    REQUIRE(qvn::testing::eventually([&] { return rig.viewers.active == 1; }, 10s));
    const auto health = httplib::Client("127.0.0.1", rig.hdhr_port).Get("/lineup_status.json");
    REQUIRE(health);
    CHECK(health->status == 200);
    CHECK(qvn::testing::eventually([&] { return rig.viewers.active == 0; }, 10s));
}

TEST_CASE("A failed recording release is not reported as a completed or already-absent lease", "[delivery][recordings]")
{
    auto& rig = fresh();
    const auto taken = rig.recordings.take(1);
    REQUIRE(taken);
    rig.recordings.fail_release = true;
    const auto answer = httplib::Client("127.0.0.1", rig.api_port).Delete("/api/v1/recordings/leases/" + taken->id,
        httplib::Headers{{"Authorization", "Bearer " + std::string(token)}});
    REQUIRE(answer);
    CHECK(answer->status == 503);
    CHECK(answer->body == R"({"code":"tuner.failed"})");
    CHECK(rig.recordings.list().size() == 1);
}

TEST_CASE("A recording of a removed tuner is refused with the code of the removal, not of a failure", "[delivery][recordings]")
{
    auto& rig = fresh();
    rig.recordings.take_gone = true;
    const auto answer = httplib::Client("127.0.0.1", rig.api_port).Post("/api/v1/recordings/leases", httplib::Headers{{"Authorization", "Bearer " + std::string(token)}},
        R"({"channel":1})", "application/json");
    REQUIRE(answer);
    CHECK(answer->status == 503);
    CHECK(answer->body == R"({"code":"tuner.gone"})");
    CHECK(rig.recordings.list().empty());
}

TEST_CASE("The components of a stream are refused before a tuner is taken and reach the opener when valid", "[delivery][components]")
{
    std::ifstream file(QVN_CONTRACT_DIR "/componentCases.json");
    const auto cases = nlohmann::json::parse(file);
    auto& rig = fresh();
    httplib::Client client("127.0.0.1", rig.hdhr_port);
    for (const auto& entry : cases.at("refusals")) {
        INFO(entry.at("name").get<std::string>());
        const auto answer = client.Get(entry.at("path").get<std::string>());
        REQUIRE(answer);
        CHECK(answer->status == entry.at("status").get<int>());
        CHECK(answer->body == entry.at("body").get<std::string>());
    }
    CHECK(rig.viewers.opened == 0);
    CHECK(rig.recordings.opened == 0);

    const auto viewer = client.Get("/auto/v1?components=video,audio:ita@0x0101");
    REQUIRE(viewer);
    CHECK(viewer->status == 200);
    CHECK(rig.viewers.picks_text() == "video,audio:ita@0x0101");

    const auto taken = rig.recordings.take(1);
    REQUIRE(taken);
    const auto recorded = client.Get("/auto/v1?lease=" + std::string(fixed_id) + "&components=subtitle");
    REQUIRE(recorded);
    CHECK(recorded->status == 200);
    CHECK(rig.recordings.picks_text() == "subtitle");
}

TEST_CASE("The rig of the shared cases is as new each time it is taken, whatever the case before left in it", "[delivery][recordings]")
{
    auto& first = fresh();
    REQUIRE(first.recordings.take(1));
    first.recordings.fail_release = true;
    first.viewers.burst = true;
    const auto opened = httplib::Client("127.0.0.1", first.hdhr_port).Get("/auto/v1?lease=" + std::string(fixed_id) + "&components=subtitle");
    REQUIRE(opened);
    REQUIRE(first.recordings.opened == 1);
    first.diagnostics->info("test.line", "A line the case wrote.");
    REQUIRE_FALSE(first.diagnostics->lines().empty());

    auto& again = fresh();

    CHECK(&again == &first);
    CHECK(again.recordings.list().empty());
    CHECK_FALSE(again.recordings.fail_release);
    CHECK(again.recordings.opened == 0);
    CHECK(again.recordings.picks_text().empty());
    CHECK_FALSE(again.viewers.burst);
    CHECK(again.viewers.opened == 0);
    CHECK(again.viewers.picks_text().empty());
    CHECK(again.diagnostics->lines().empty());
    CHECK(again.recordings.take(1).has_value());
}