#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <expected>
#include <fstream>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <nlohmann/json.hpp>

#include "../support/eventually.hpp"
#include "application/diagnostics.hpp"
#include "delivery/channel_refusal_documents.hpp"
#include "delivery/hdhomerun_frontend.hpp"
#include "native_api_doubles.hpp"
#include "recording_diagnostics.hpp"
#include "refusal.hpp"
#include "settable_lineup.hpp"

using namespace qvn::delivery;
using Catch::Matchers::ContainsSubstring;
using qvn::application::NumberedService;
using qvn::application::ScannedService;
using qvn::domain::ServiceId;

namespace {

/// @brief Returns queued test packets and the configured stream end.
class QueuedStream final : public qvn::application::ChannelStream {
public:
    /// @brief Makes a stream and counts it as open.
    /// @param chunks What the reads give, in order.
    /// @param end The end the stream gives once the chunks are read.
    /// @param open Counts the streams that are open.
    /// @param fail Whether the read throws instead of giving the end.
    QueuedStream(std::deque<std::vector<std::uint8_t>> chunks, qvn::application::StreamEnd end, std::atomic<int>& open, bool fail)
        : chunks_(std::move(chunks)), end_(end), open_(open), fail_(fail)
    {
        ++open_;
    }

    /// @brief Counts the stream as closed.
    ~QueuedStream() override { --open_; }

    /// @inheritdoc
    /// @exception std::runtime_error When the stream was made to fail and its chunks are read.
    std::expected<std::vector<std::uint8_t>, qvn::application::StreamEnd> read(std::chrono::milliseconds) override
    {
        if (chunks_.empty()) {
            if (fail_) { throw std::runtime_error("Fixture stream failed"); }
            return std::unexpected(end_);
        }
        auto next = std::move(chunks_.front());
        chunks_.pop_front();
        return next;
    }

private:
    /// @brief What the reads give, in order.
    std::deque<std::vector<std::uint8_t>> chunks_;
    /// @brief The end the stream gives once the chunks are read.
    qvn::application::StreamEnd end_;
    /// @brief Counts the streams that are open.
    std::atomic<int>& open_;
    /// @brief Whether the read throws instead of giving the end.
    bool fail_;
};

/// @brief Opens queued streams, or the refusal a case sets.
class FakeStreams final : public qvn::application::ChannelStreams {
public:
    /// @inheritdoc
    std::expected<std::unique_ptr<qvn::application::ChannelStream>, qvn::application::ChannelOpenError> open(std::uint32_t number) override
    {
        const std::scoped_lock lock(mutex);
        asked.push_back(number);
        if (busy_times > 0) {
            --busy_times;
            return std::unexpected(qvn::application::ChannelOpenError::tuner_busy);
        }
        if (refusal) {
            return std::unexpected(*refusal);
        }
        return std::make_unique<QueuedStream>(chunks, end, open_streams, fail);
    }

    /// @brief Guards the members below it.
    mutable std::mutex mutex;
    /// @brief The channels asked for, in order.
    std::vector<std::uint32_t> asked;
    /// @brief The refusal every opening gives, when set.
    std::optional<qvn::application::ChannelOpenError> refusal;
    /// @brief How many asks answer that the tuners are held before the others are served.
    int busy_times = 0;
    /// @brief What the reads of each stream give.
    std::deque<std::vector<std::uint8_t>> chunks;
    /// @brief The end each stream gives once its chunks are read.
    qvn::application::StreamEnd end = qvn::application::StreamEnd::source_ended;
    /// @brief How many streams are open.
    std::atomic<int> open_streams{0};
    /// @brief Whether the reads throw instead of giving the end.
    bool fail = false;
};

/// @brief Writes the lines a port took as text, one for each line: the level in brackets, the site, the message.
/// @param diagnostics The port.
/// @return The text.
std::string text_of(const qvn::testing::RecordingDiagnostics& diagnostics)
{
    std::string text;
    for (const auto& line : diagnostics.lines()) {
        text += "[" + std::string(qvn::application::name_of(line.level)) + "] " + line.site + ": " + line.message + "\n";
    }
    return text;
}

/// @brief Holds a frontend with the fakes it reads and the lines it writes.
struct Rig {
    /// @brief Makes a rig with one channel.
    /// @param bounds The bounds of the streams.
    explicit Rig(HdHomeRunStreamBounds bounds = {})
        : frontend(DeviceIdentity{"10AB12CD", "Quven tuner", "", 1}, lineup, streams, recordings, scans, diagnostics, bounds)
    {
        diagnostics->take_from(qvn::application::DiagnosticLevel::trace);
        lineup.listed.push_back(NumberedService{ScannedService{8572, 203, ServiceId(1551), std::nullopt, "Rai 1"}, 1});
    }

    /// @brief Keeps the lines the frontend writes.
    std::shared_ptr<qvn::testing::RecordingDiagnostics> diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();

    /// @brief Gets the lines the frontend wrote as text.
    /// @return The text.
    [[nodiscard]] std::string written() const { return text_of(*diagnostics); }

    /// @brief The line-up the frontend reads.
    qvn::testing::SettableLineup lineup;
    /// @brief The streams the frontend opens.
    FakeStreams streams;
    /// @brief The recording leases, disabled.
    qvn::application::DisabledRecordingLeases recordings;
    /// @brief The scans the frontend reads.
    qvn::testing::ScriptedScans scans;
    /// @brief The frontend under test.
    HdHomeRunFrontend frontend;
};

} // namespace

TEST_CASE("A client reads the device and the line-up at the address it reached them by", "[delivery][frontend]")
{
    Rig rig;
    const auto port = rig.frontend.start("127.0.0.1", 0);
    REQUIRE(port.has_value());
    httplib::Client client("127.0.0.1", *port);
    const std::string base = "http://127.0.0.1:" + std::to_string(*port);

    const auto discover = client.Get("/discover.json");
    const auto lineup = client.Get("/lineup.json");
    const auto status = client.Get("/lineup_status.json");

    REQUIRE(discover);
    CHECK(discover->status == 200);
    CHECK_THAT(discover->body, ContainsSubstring("\"BaseURL\":\"" + base + "\""));
    CHECK_THAT(discover->body, ContainsSubstring("\"TunerCount\":1"));
    REQUIRE(lineup);
    CHECK(lineup->body == "[{\"GuideNumber\":\"1\",\"GuideName\":\"Rai 1\",\"URL\":\"" + base + "/auto/v1\"}]");
    REQUIRE(status);
    CHECK_THAT(status->body, ContainsSubstring("\"ScanInProgress\":0"));
}

TEST_CASE("The line-up status follows the scan of the moment of the request and starts none", "[delivery][frontend]")
{
    Rig rig;
    const auto port = rig.frontend.start("127.0.0.1", 0).value();
    httplib::Client client("127.0.0.1", port);

    { const std::scoped_lock lock(rig.scans.mutex); rig.scans.current = {.running = true, .asked = 18, .total = 36, .services = 60}; }
    const auto running = client.Get("/lineup_status.json");
    { const std::scoped_lock lock(rig.scans.mutex); rig.scans.current.running = false; }
    const auto ended = client.Get("/lineup_status.json");

    REQUIRE(running);
    CHECK(running->body == R"({"ScanInProgress":1,"Progress":50,"Found":60})");
    REQUIRE(ended);
    CHECK_THAT(ended->body, ContainsSubstring("\"ScanInProgress\":0"));
    CHECK(rig.scans.started == 0);
    CHECK(rig.scans.stopped == 0);
}

TEST_CASE("The line-up served is the one of the moment of the request", "[delivery][frontend]")
{
    Rig rig;
    const auto port = rig.frontend.start("127.0.0.1", 0).value();
    httplib::Client client("127.0.0.1", port);
    { const std::scoped_lock lock(rig.lineup.mutex); rig.lineup.listed.clear(); }

    const auto lineup = client.Get("/lineup.json");

    REQUIRE(lineup);
    CHECK(lineup->body == "[]");
}

TEST_CASE("A host header that is no address is refused and never written into a document", "[delivery][frontend]")
{
    Rig rig;
    const auto port = rig.frontend.start("127.0.0.1", 0).value();
    httplib::Client client("127.0.0.1", port);

    const auto hostile = client.Get("/discover.json", httplib::Headers{{"Host", "evil.test/\"},{\"x\":\""}});
    const auto oversized = client.Get("/lineup.json", httplib::Headers{{"Host", std::string(300, 'a')}});

    REQUIRE(hostile);
    CHECK(hostile->status == 400);
    CHECK(hostile->body.find("evil") == std::string::npos);
    REQUIRE(oversized);
    CHECK(oversized->status == 400);
    // Serving ends first: its threads write the log read below.
    rig.frontend.stop();
    CHECK_THAT(rig.written(), ContainsSubstring("[warning]"));
}

TEST_CASE("An unknown path and a write to a document are refused", "[delivery][frontend]")
{
    Rig rig;
    const auto port = rig.frontend.start("127.0.0.1", 0).value();
    httplib::Client client("127.0.0.1", port);

    const auto unknown = client.Get("/lineup.xml");
    const auto written = client.Post("/lineup.json", std::string(100'000, 'x'), "application/json");

    REQUIRE(unknown);
    CHECK(unknown->status == 404);
    REQUIRE(written);
    CHECK(written->status >= 400);
}

TEST_CASE("A second start is refused, a busy port is named, and stop is safe twice", "[delivery][frontend]")
{
    Rig first;
    Rig second;
    const auto port = first.frontend.start("127.0.0.1", 0).value();

    const auto again = first.frontend.start("127.0.0.1", 0);
    const auto taken = second.frontend.start("127.0.0.1", port);

    REQUIRE_FALSE(again.has_value());
    CHECK(refusal_of(again) == FrontendError::already_started);
    REQUIRE_FALSE(taken.has_value());
    CHECK(refusal_of(taken) == FrontendError::bind_failed);
    CHECK(code_of(FrontendError::bind_failed) == "frontend.bind_failed");
    // Serving ends first: its threads write the log read below.
    second.frontend.stop();
    CHECK_THAT(second.written(), ContainsSubstring("[error]"));

    first.frontend.stop();
    first.frontend.stop();
    CHECK_THAT(first.written(), ContainsSubstring("[info]"));
    CHECK_FALSE(httplib::Client("127.0.0.1", port).Get("/discover.json"));
}

TEST_CASE("Each request is logged at debug with its status", "[delivery][frontend]")
{
    Rig rig;
    const auto port = rig.frontend.start("127.0.0.1", 0).value();

    httplib::Client("127.0.0.1", port).Get("/discover.json");
    rig.frontend.stop();

    CHECK_THAT(rig.written(), ContainsSubstring("[debug]") && ContainsSubstring("frontend.request") && ContainsSubstring("HDHomeRun GET /discover.json -> 200"));
}

TEST_CASE("A channel is streamed as a transport stream until its source ends, and the tuner is given back", "[delivery][frontend][stream]")
{
    Rig rig;
    rig.streams.chunks = {std::vector<std::uint8_t>(188, 0x47), std::vector<std::uint8_t>(376, 0x11)};
    const auto port = rig.frontend.start("127.0.0.1", 0).value();
    httplib::Client client("127.0.0.1", port);

    const auto answer = client.Get("/auto/v7");

    REQUIRE(answer);
    CHECK(answer->status == 200);
    CHECK(answer->get_header_value("Content-Type") == "video/mp2t");
    CHECK(answer->body == std::string(188, '\x47') + std::string(376, '\x11'));
    { const std::scoped_lock lock(rig.streams.mutex); CHECK(rig.streams.asked == std::vector<std::uint32_t>{7}); }
    // The stream is released after the client has its answer.
    rig.frontend.stop();
    CHECK(rig.streams.open_streams == 0);
}

TEST_CASE("A channel whose tuners are all held is refused as an HDHomeRun refuses it", "[delivery][frontend][stream]")
{
    HdHomeRunStreamBounds bounds;
    bounds.departure_grace = std::chrono::milliseconds(5);
    bounds.departure_poll = std::chrono::milliseconds(1);
    Rig rig(bounds);
    { const std::scoped_lock lock(rig.streams.mutex); rig.streams.refusal = qvn::application::ChannelOpenError::tuner_busy; }
    const auto port = rig.frontend.start("127.0.0.1", 0).value();
    httplib::Client client("127.0.0.1", port);

    const auto answer = client.Get("/auto/v1");

    REQUIRE(answer);
    CHECK(answer->status == 503);
    CHECK(answer->get_header_value("X-HDHomeRun-Error") == "805 All Tuners In Use");
    { const std::scoped_lock lock(rig.streams.mutex); CHECK(rig.streams.asked.size() > 1); }
    // Serving ends first: its threads write the log read below.
    rig.frontend.stop();
    CHECK_THAT(rig.written(), ContainsSubstring("tuner.busy"));
    // A busy tuner is an ordinary refusal, not a warning.
    CHECK(rig.diagnostics->count(qvn::application::DiagnosticLevel::info, "hdhomerun.channel_refused") == 1);
    CHECK(rig.diagnostics->count(qvn::application::DiagnosticLevel::warning, "hdhomerun.channel_refused") == 0);
}

TEST_CASE("A tuner a leaving viewer still holds is asked again before the channel is refused", "[delivery][frontend][stream]")
{
    Rig rig;
    {
        const std::scoped_lock lock(rig.streams.mutex);
        rig.streams.busy_times = 3;
        rig.streams.chunks.emplace_back(188, std::uint8_t{0x47});
    }
    const auto port = rig.frontend.start("127.0.0.1", 0).value();
    httplib::Client client("127.0.0.1", port);

    const auto answer = client.Get("/auto/v1");

    REQUIRE(answer);
    CHECK(answer->status == 200);
    CHECK(answer->body == std::string(188, '\x47'));
    rig.frontend.stop();
    CHECK(rig.streams.asked.size() == 4);
}

TEST_CASE("Viewers that wait for a busy tuner are bounded and the next is refused at once", "[delivery][frontend][stream]")
{
    HdHomeRunStreamBounds bounds;
    bounds.waiting_viewers = 1;
    // Only the freed tuner may end this wait.
    bounds.departure_grace = std::chrono::seconds(30);
    bounds.departure_poll = std::chrono::milliseconds(1);
    Rig rig(bounds);
    { const std::scoped_lock lock(rig.streams.mutex); rig.streams.refusal = qvn::application::ChannelOpenError::tuner_busy; }
    const auto port = rig.frontend.start("127.0.0.1", 0).value();
    std::array<int, 3> statuses{};
    std::atomic<int> answered{0};
    {
        std::vector<std::jthread> askers;
        askers.reserve(statuses.size());
        for (std::size_t at = 0; at < statuses.size(); ++at) {
            askers.emplace_back([&, at] {
                httplib::Client client("127.0.0.1", port);
                const auto answer = client.Get("/auto/v1");
                statuses[at] = answer ? answer->status : 0;
                ++answered;
            });
        }
        CHECK(qvn::testing::eventually([&] { return answered.load() == 2; }));
        const std::scoped_lock lock(rig.streams.mutex);
        rig.streams.chunks.emplace_back(188, std::uint8_t{0x47});
        rig.streams.refusal.reset();
    }

    CHECK(std::ranges::count(statuses, 503) == 2);
    CHECK(std::ranges::count(statuses, 200) == 1);
    rig.frontend.stop();
}

TEST_CASE("A channel the line-up does not hold is not found, and one without signal is unavailable", "[delivery][frontend][stream]")
{
    Rig rig;
    const auto port = rig.frontend.start("127.0.0.1", 0).value();
    httplib::Client client("127.0.0.1", port);

    { const std::scoped_lock lock(rig.streams.mutex); rig.streams.refusal = qvn::application::ChannelOpenError::unknown_channel; }
    const auto unknown = client.Get("/auto/v999");
    { const std::scoped_lock lock(rig.streams.mutex); rig.streams.refusal = qvn::application::ChannelOpenError::no_signal; }
    const auto silent = client.Get("/auto/v1");

    REQUIRE(unknown);
    CHECK(unknown->status == 404);
    CHECK(unknown->body == R"({"code":"channel.unknown"})");
    REQUIRE(silent);
    CHECK(silent->status == 503);
    CHECK(silent->body == R"({"code":"tuner.no_signal"})");
    CHECK(silent->get_header_value("X-HDHomeRun-Error").empty());
}

TEST_CASE("An address that names no channel number never reaches the tuner", "[delivery][frontend][stream]")
{
    Rig rig;
    const auto port = rig.frontend.start("127.0.0.1", 0).value();
    httplib::Client client("127.0.0.1", port);

    for (const char* path : {"/auto/v", "/auto/v-1", "/auto/v1x", "/auto/v4294967296", "/auto/v0", "/auto/v1/..", "/auto/1"}) {
        const auto answer = client.Get(path);
        REQUIRE(answer);
        CHECK(answer->status == 404);
    }

    { const std::scoped_lock lock(rig.streams.mutex); CHECK(rig.streams.asked.empty()); }
}

TEST_CASE("A channel that delivers nothing for its idle bound ends and gives the tuner back while its viewer stays", "[delivery][frontend][stream]")
{
    using namespace std::chrono_literals;
    Rig rig(HdHomeRunStreamBounds{20ms});
    rig.streams.chunks = {std::vector<std::uint8_t>(188, 0x47)};
    rig.streams.end = qvn::application::StreamEnd::idle;
    const auto port = rig.frontend.start("127.0.0.1", 0).value();
    httplib::Client client("127.0.0.1", port);
    client.set_read_timeout(5s);
    const auto began = std::chrono::steady_clock::now();

    std::string body;
    const auto answer = client.Get("/auto/v1", [&body](const char* data, std::size_t size) { body.append(data, size); return true; });

    const auto lasted = std::chrono::steady_clock::now() - began;
    REQUIRE(answer);
    CHECK(answer->status == 200);
    CHECK(body.size() == 188);
    CHECK(lasted >= 20ms);
    CHECK(qvn::testing::eventually([&] { return rig.streams.open_streams == 0; }, 10s));
    rig.frontend.stop();
    CHECK_THAT(rig.written(), ContainsSubstring("Channel 1 ended for a viewer: stream.idle."));
}

TEST_CASE("A viewer who leaves an idle channel gives the tuner back", "[delivery][frontend][stream]")
{
    Rig rig;
    rig.streams.chunks = {std::vector<std::uint8_t>(188, 0x47)};
    rig.streams.end = qvn::application::StreamEnd::idle;
    const auto port = rig.frontend.start("127.0.0.1", 0).value();
    {
        httplib::Client client("127.0.0.1", port);
        const auto answer = client.Get("/auto/v1", [](const char*, std::size_t) { return false; });
        CHECK_FALSE(answer);
    }

    CHECK(qvn::testing::eventually([&] { return rig.streams.open_streams == 0; }, std::chrono::seconds(10)));
}

TEST_CASE("A viewer cut off for being slow sees the stream end", "[delivery][frontend][stream]")
{
    Rig rig;
    rig.streams.chunks = {std::vector<std::uint8_t>(188, 0x47)};
    rig.streams.end = qvn::application::StreamEnd::too_slow;
    const auto port = rig.frontend.start("127.0.0.1", 0).value();
    httplib::Client client("127.0.0.1", port);

    const auto answer = client.Get("/auto/v1");

    REQUIRE(answer);
    CHECK(answer->body.size() == 188);
    // Serving ends first: its threads write the log read below.
    rig.frontend.stop();
    CHECK_THAT(rig.written(), ContainsSubstring("stream.too_slow"));
    CHECK(rig.streams.open_streams == 0);
}

TEST_CASE("The HDHomeRun stream names a pipe refusal in the shared contract", "[delivery][frontend][stream]")
{
    std::ifstream file(QVN_CONTRACT_DIR "/nativeApiCases.json");
    const auto contract = nlohmann::json::parse(file);
    Rig rig;
    const auto port = rig.frontend.start("127.0.0.1", 0).value();
    httplib::Client client("127.0.0.1", port);
    constexpr std::array known{
        std::pair{"tuner.plp_required", qvn::application::ChannelOpenError::plp_required},
        std::pair{"tuner.plp_unsupported", qvn::application::ChannelOpenError::plp_unsupported},
        std::pair{"tuner.gone", qvn::application::ChannelOpenError::tuner_gone},
        std::pair{"tuner.cancelled", qvn::application::ChannelOpenError::cancelled},
    };
    for (const auto& entry : contract.at("streamRefusals")) {
        const auto code = entry.at("code").get<std::string>();
        const auto found = std::ranges::find(known, code, &decltype(known)::value_type::first);
        REQUIRE(found != known.end());
        { const std::scoped_lock lock(rig.streams.mutex); rig.streams.refusal = found->second; }
        const auto answer = client.Get("/auto/v1");
        REQUIRE(answer);
        CHECK(answer->status == entry.at("status").get<int>());
        CHECK(answer->body == entry.at("body").get<std::string>());
    }
}

TEST_CASE("A viewer refused for any reason is told its code in the body, with the status an HDHomeRun client reads", "[delivery][frontend][stream]")
{
    using qvn::application::ChannelOpenError;
    /// @brief A refusal and the answer it gets.
    struct Expected {
        /// @brief The refusal of the opening.
        ChannelOpenError error;
        /// @brief The status of the answer.
        int status;
        /// @brief The code in the body.
        std::string code;
        /// @brief Whether the answer says that the tuners are held.
        bool busy;
    };
    const std::array expected{
        Expected{ChannelOpenError::unknown_channel, 404, "channel.unknown", false},
        Expected{ChannelOpenError::tuner_busy, 503, "tuner.busy", true},
        Expected{ChannelOpenError::no_signal, 503, "tuner.no_signal", false},
        Expected{ChannelOpenError::failed, 503, "tuner.failed", false},
        Expected{ChannelOpenError::lease_unknown, 503, "lease.unknown", false},
        Expected{ChannelOpenError::lease_channel_mismatch, 503, "lease.channel_mismatch", false},
        Expected{ChannelOpenError::recording_disabled, 503, "recording.disabled", false},
        Expected{ChannelOpenError::plp_required, 503, "tuner.plp_required", false},
        Expected{ChannelOpenError::plp_unsupported, 503, "tuner.plp_unsupported", false},
        Expected{ChannelOpenError::cancelled, 409, "tuner.cancelled", false},
        Expected{ChannelOpenError::tuner_gone, 503, "tuner.gone", false},
    };
    HdHomeRunStreamBounds bounds;
    bounds.departure_grace = std::chrono::milliseconds(5);
    bounds.departure_poll = std::chrono::milliseconds(1);
    Rig rig(bounds);
    const auto port = rig.frontend.start("127.0.0.1", 0).value();
    httplib::Client client("127.0.0.1", port);
    for (const auto& each : expected) {
        INFO(each.code);
        { const std::scoped_lock lock(rig.streams.mutex); rig.streams.refusal = each.error; }
        const auto answer = client.Get("/auto/v1");
        REQUIRE(answer);
        CHECK(answer->status == each.status);
        CHECK(answer->body == R"({"code":")" + each.code + R"("})");
        CHECK(answer->get_header_value("Content-Type") == "application/json");
        CHECK(answer->get_header_value("X-HDHomeRun-Error") == (each.busy ? "805 All Tuners In Use" : ""));
    }
    rig.frontend.stop();
}

TEST_CASE("A recording refused keeps the statuses of the lease routes and no header", "[delivery][frontend][stream]")
{
    using qvn::application::ChannelOpenError;
    using qvn::application::Requester;
    /// @brief A refusal and the status of the answer.
    struct Expected {
        /// @brief The refusal of the opening.
        ChannelOpenError error;
        /// @brief The status of the answer.
        int status;
    };
    const std::array expected{
        Expected{ChannelOpenError::unknown_channel, 404}, Expected{ChannelOpenError::lease_unknown, 404},
        Expected{ChannelOpenError::tuner_busy, 409}, Expected{ChannelOpenError::cancelled, 409},
        Expected{ChannelOpenError::lease_channel_mismatch, 409}, Expected{ChannelOpenError::recording_disabled, 403},
        Expected{ChannelOpenError::no_signal, 503}, Expected{ChannelOpenError::failed, 503},
        Expected{ChannelOpenError::plp_required, 503}, Expected{ChannelOpenError::plp_unsupported, 503},
        Expected{ChannelOpenError::tuner_gone, 503},
    };
    for (const auto& each : expected) {
        INFO(qvn::application::code_of(each.error));
        httplib::Response response;
        qvn::delivery::ChannelRefusalDocuments().write(each.error, Requester::recording, response);
        CHECK(response.status == each.status);
        CHECK(response.body == R"({"code":")" + std::string(qvn::application::code_of(each.error)) + R"("})");
        CHECK_FALSE(response.has_header("X-HDHomeRun-Error"));
    }
    Rig rig;
    const auto port = rig.frontend.start("127.0.0.1", 0).value();
    httplib::Client client("127.0.0.1", port);
    const auto lease = client.Get("/auto/v1?lease=absent");
    REQUIRE(lease);
    CHECK(lease->status == 404);
    CHECK(lease->body == R"({"code":"lease.unknown"})");
    CHECK(lease->get_header_value("X-HDHomeRun-Error").empty());
    rig.frontend.stop();
}

TEST_CASE("A viewer of a removed tuner is told so in the body and the log, and one of a failed tuner is told so in the body only", "[delivery][frontend][stream]")
{
    Rig rig;
    const auto port = rig.frontend.start("127.0.0.1", 0).value();
    httplib::Client client("127.0.0.1", port);

    { const std::scoped_lock lock(rig.streams.mutex); rig.streams.refusal = qvn::application::ChannelOpenError::tuner_gone; }
    const auto gone = client.Get("/auto/v1");
    { const std::scoped_lock lock(rig.streams.mutex); rig.streams.refusal = qvn::application::ChannelOpenError::failed; }
    const auto failed = client.Get("/auto/v1");

    REQUIRE(gone);
    CHECK(gone->status == 503);
    CHECK(gone->body == R"({"code":"tuner.gone"})");
    REQUIRE(failed);
    CHECK(failed->status == 503);
    CHECK(failed->body == R"({"code":"tuner.failed"})");
    rig.frontend.stop();
    CHECK(rig.diagnostics->count(qvn::application::DiagnosticLevel::warning, "hdhomerun.channel_refused") == 2);
}

TEST_CASE("A published full-range channel number can be opened by a viewer", "[delivery][frontend][stream]")
{
    Rig rig;
    rig.lineup.listed = {{ScannedService{1, 2, ServiceId(3), std::nullopt, "High"}, 4294967295u}};
    rig.streams.chunks = {std::vector<std::uint8_t>(188, 0x47)};
    const auto port = rig.frontend.start("127.0.0.1", 0);
    REQUIRE(port);
    httplib::Client client("127.0.0.1", *port);
    const auto listing = client.Get("/lineup.json");
    REQUIRE(listing);
    const auto document = nlohmann::json::parse(listing->body);
    REQUIRE(document.size() == 1);
    CHECK(document[0]["GuideNumber"] == "4294967295");
    CHECK(document[0]["URL"] == "http://127.0.0.1:" + std::to_string(*port) + "/auto/v4294967295");
    const auto stream = client.Get("/auto/v4294967295");
    REQUIRE(stream);
    CHECK(stream->status == 200);
    CHECK(stream->body.size() == 188);
    rig.frontend.stop();
    CHECK(rig.streams.asked == std::vector<std::uint32_t>{4294967295u});
}

TEST_CASE("The listener serves, streams and stops, and no line is lost to a formatting failure", "[delivery][frontend]")
{
    Rig rig;
    const auto port = rig.frontend.start("127.0.0.1", 0);
    REQUIRE(port);
    httplib::Client client("127.0.0.1", *port);
    const auto result = client.Get("/discover.json");
    REQUIRE(result);
    CHECK(result->status == 200);
    { const std::scoped_lock lock(rig.streams.mutex); rig.streams.chunks = {std::vector<std::uint8_t>(188, 0x47)}; }
    const auto stream = client.Get("/auto/v1");
    REQUIRE(stream);
    CHECK(stream->body.size() == 188);
    CHECK_NOTHROW(rig.frontend.stop());
    CHECK(rig.streams.open_streams == 0);
    CHECK(rig.diagnostics->lost() == 0);
}

TEST_CASE("An unexpected stream reader failure closes that response and leaves the listener usable", "[delivery][frontend][stream]")
{
    Rig rig;
    rig.streams.fail = true;
    const auto port = rig.frontend.start("127.0.0.1", 0);
    REQUIRE(port);
    httplib::Client client("127.0.0.1", *port);
    CHECK_FALSE(client.Get("/auto/v1"));
    const auto healthy = client.Get("/discover.json");
    REQUIRE(healthy);
    CHECK(healthy->status == 200);
    rig.frontend.stop();
    CHECK(rig.streams.open_streams == 0);
    CHECK_THAT(rig.written(), ContainsSubstring("Channel stream could not continue: Fixture stream failed."));
}
