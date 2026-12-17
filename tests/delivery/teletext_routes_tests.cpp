#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <fstream>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <httplib.h>
#include <nlohmann/json.hpp>

#include "../application/teletext_service_stream.hpp"
#include "../application/teletext_session_fakes.hpp"
#include "../support/precondition_trap.hpp"
#include "../support/recording_diagnostics.hpp"
#include "delivery/teletext_routes.hpp"
#include "served_routes.hpp"

using namespace qvn;
using namespace std::chrono_literals;
using Json = nlohmann::json;
using testing::Served;

namespace {

/// @brief The packet identifier the fixture channels carry teletext on.
constexpr std::uint16_t pid = testing::teletext_pid;

/// @brief Makes the limits of the sessions of a case.
/// @param open_wait How long a request waits for a channel to open.
/// @return The limits.
application::teletext::TeletextSessionLimits sessions_with(std::chrono::milliseconds open_wait)
{
    auto made = testing::limits(30000ms);
    made.open_wait = open_wait;
    return made;
}

/// @brief Joins the text of every line a port recorded.
/// @param diagnostics The port.
/// @return The text, a line for each message.
std::string text_of(const testing::RecordingDiagnostics& diagnostics)
{
    std::string text;
    for (const auto& line : diagnostics.lines()) { text += line.message + "\n"; }
    return text;
}

/// @brief Holds the table of sessions, its fakes, the port of the routes and the routes.
struct Rig {
    /// @brief Makes a rig.
    /// @param chosen The times of the routes.
    /// @param open_wait How long a request waits for a channel to open.
    explicit Rig(delivery::TeletextRouteTimes chosen = delivery::TeletextRouteTimes{2000ms, 50ms}, std::chrono::milliseconds open_wait = 10s)
        : sessions_limits(sessions_with(open_wait)), times(chosen)
    {
    }

    /// @brief Keeps the lines the routes write.
    std::shared_ptr<testing::RecordingDiagnostics> route_log = std::make_shared<testing::RecordingDiagnostics>();
    /// @brief Opens the streams of the sessions.
    testing::ScriptedStreams streams;
    /// @brief Tells the PID of each channel.
    testing::FixedPids pids;
    /// @brief The limits of the sessions.
    application::teletext::TeletextSessionLimits sessions_limits;
    /// @brief Takes the reports of the sessions, and does nothing with them.
    application::teletext::SilentSessionObserver observer;
    /// @brief Keeps the lines the sessions write.
    testing::RecordingDiagnostics diagnostics;
    /// @brief The clock the sessions read.
    application::SystemSteadyClock clock;
    /// @brief The table of sessions.
    application::teletext::TeletextSessions sessions{streams, pids, clock, sessions_limits, observer, diagnostics};
    /// @brief The times of the routes.
    delivery::TeletextRouteTimes times;
    /// @brief The routes under test.
    delivery::TeletextRoutes routes{sessions, route_log, times};
};

/// @brief Reads the body of a stream as it arrives and tells when a text has been seen.
class Collected final {
public:
    /// @brief Keeps a chunk of the body.
    /// @param data The chunk.
    /// @param size Its size.
    /// @return `false` once the case told it to leave; otherwise `true`.
    bool receive(const char* data, std::size_t size)
    {
        const std::scoped_lock lock(mutex);
        body.append(data, size);
        return !leaving.load();
    }

    /// @brief Makes the next chunk end the download, as a client that goes away does.
    void leave() { leaving = true; }

    /// @brief Tells whether the body holds a text.
    /// @param text The text.
    /// @return `true` if it does; otherwise `false`.
    [[nodiscard]] bool contains(const std::string& text) const
    {
        const std::scoped_lock lock(mutex);
        return body.contains(text);
    }

    /// @brief Gets what was received.
    /// @return The body so far.
    [[nodiscard]] std::string text() const
    {
        const std::scoped_lock lock(mutex);
        return body;
    }

private:
    /// @brief Guards the body.
    mutable std::mutex mutex;
    /// @brief What was received.
    std::string body;
    /// @brief Whether the next chunk ends the download.
    std::atomic<bool> leaving{false};
};

/// @brief Reads an event stream on a thread until the server ends it.
class Listening final {
public:
    /// @brief Starts reading a path.
    /// @param served The server.
    /// @param path The path of the stream.
    Listening(const Served& served, const std::string& path)
        : worker_([this, port = served.port(), path] {
              httplib::Client client("127.0.0.1", port);
              client.set_read_timeout(10, 0);
              const auto answer = client.Get(path, [this](const char* data, std::size_t size) { return collected.receive(data, size); });
              status = answer ? answer->status : -1;
              finished = true;
          })
    {
    }

    /// @brief Waits for the reading to end.
    ~Listening() { worker_.join(); }

    Listening(const Listening&) = delete;
    Listening& operator=(const Listening&) = delete;

    /// @brief What was received.
    Collected collected;
    /// @brief The status of the answer, or -1 when there was none.
    std::atomic<int> status{0};
    /// @brief Whether the reading ended.
    std::atomic<bool> finished{false};

private:
    /// @brief The thread that reads.
    std::thread worker_;
};

/// @brief Opens a channel, gives it bytes and reads the list of its pages.
/// @param served The server.
/// @param streams The streams the sessions open.
/// @param channel The channel.
/// @param bytes What the channel sends.
/// @return The list.
Json first_list(Served& served, testing::ScriptedStreams& streams, std::uint32_t channel, const std::vector<std::uint8_t>& bytes)
{
    const auto asked = served.get("/api/v1/channels/" + std::to_string(channel) + "/teletext");
    REQUIRE(asked);
    streams.state_of(channel)->push(bytes);
    const auto listed = served.get("/api/v1/channels/" + std::to_string(channel) + "/teletext?wait=2000");
    REQUIRE(listed);
    return Json::parse(listed->body);
}

} // namespace

TEST_CASE("The list of a channel gives the pages its teletext has sent", "[delivery][teletext][routes]")
{
    Rig rig;
    Served served(rig.routes);

    const auto listed = first_list(served, rig.streams, 7, testing::service_stream(pid));

    REQUIRE(listed["pages"].size() >= 1);
    CHECK(listed["pages"][0]["page"].get<std::string>() == "110");
    CHECK(listed["sequence"].get<unsigned>() >= 1);
}

TEST_CASE("The first request opens the channel once and later ones share it", "[delivery][teletext][routes]")
{
    Rig rig;
    Served served(rig.routes);

    CHECK(served.get("/api/v1/channels/7/teletext")->status == 200);
    CHECK(served.get("/api/v1/channels/7/teletext")->status == 200);

    CHECK(rig.streams.opens == 1);
}

TEST_CASE("A page is served as a grid of cells and may be waited for", "[delivery][teletext][routes]")
{
    Rig rig;
    Served served(rig.routes);
    REQUIRE(served.get("/api/v1/channels/7/teletext"));
    rig.streams.state_of(7)->push(testing::service_stream(pid));

    const auto answer = served.get("/api/v1/channels/7/teletext/110?wait=3000");

    REQUIRE(answer);
    CHECK(answer->status == 200);
    CHECK(answer->get_header_value("Content-Type") == "application/json");
    const auto page = Json::parse(answer->body);
    CHECK(page["page"].get<std::string>() == "110");
    CHECK(page["pts"].get<std::uint64_t>() == 90'000);
    CHECK(page["rows"].size() == 25);
    CHECK(page["rows"][1][0][0].get<std::string>() == "o");
}

TEST_CASE("A page is found by its sub-code and a sub-code not held is unknown", "[delivery][teletext][routes]")
{
    Rig rig;
    Served served(rig.routes);
    const auto listed = first_list(served, rig.streams, 7, testing::service_stream(pid));
    const std::string subcode = listed["pages"][0]["subcodes"][0].get<std::string>();

    const auto held = served.get("/api/v1/channels/7/teletext/110/" + subcode);
    const auto missing = served.get("/api/v1/channels/7/teletext/110/ffff");

    REQUIRE(held);
    CHECK(held->status == 200);
    CHECK(Json::parse(held->body)["subcode"].get<std::string>() == subcode);
    REQUIRE(missing);
    CHECK(missing->status == 404);
    CHECK(missing->body == R"({"code":"teletext.page_unknown"})");
}

TEST_CASE("A page that never comes is unknown after the wait the request asked for", "[delivery][teletext][routes]")
{
    Rig rig;
    Served served(rig.routes);

    const auto answer = served.get("/api/v1/channels/7/teletext/199?wait=10");

    REQUIRE(answer);
    CHECK(answer->status == 404);
    CHECK(answer->body == R"({"code":"teletext.page_unknown"})");
}

TEST_CASE("A page wait ends when the channel ends", "[delivery][teletext][routes]")
{
    Rig rig{delivery::TeletextRouteTimes{60'000ms, 50ms}};
    Served served(rig.routes);
    const auto started = std::chrono::steady_clock::now();
    int status = 0;
    std::thread asking([&] {
        const auto answer = served.get("/api/v1/channels/7/teletext/199?wait=60000");
        status = answer ? answer->status : -1;
    });
    REQUIRE(testing::eventually([&] { return rig.streams.opens == 1; }));

    rig.streams.state_of(7)->end(application::StreamEnd::source_ended);
    asking.join();

    CHECK(status == 404);
    CHECK(std::chrono::steady_clock::now() - started < 30s);
}

TEST_CASE("A wait longer than the limit is cut to the limit", "[delivery][teletext][routes]")
{
    // The limit is 10 ms; the wait asked is years.
    Rig rig{delivery::TeletextRouteTimes{10ms, 50ms}};
    Served served(rig.routes);
    const auto started = std::chrono::steady_clock::now();

    const auto answer = served.get("/api/v1/channels/7/teletext/199?wait=4000000000");

    REQUIRE(answer);
    CHECK(answer->status == 404);
    CHECK(std::chrono::steady_clock::now() - started < 5000ms);
}

TEST_CASE("A page number that cannot be one is unknown without opening the channel", "[delivery][teletext][routes]")
{
    Rig rig;
    Served served(rig.routes);
    const auto path = GENERATE(as<std::string>{}, "/api/v1/channels/7/teletext/1ff", "/api/v1/channels/7/teletext/910",
        "/api/v1/channels/7/teletext/0aa", "/api/v1/channels/7/teletext/1zz", "/api/v1/channels/7/teletext/11",
        "/api/v1/channels/7/teletext/1100", "/api/v1/channels/7/teletext/110/00", "/api/v1/channels/7/teletext/110/00000",
        "/api/v1/channels/7/teletext/110/gggg", "/api/v1/channels/7/teletext/subtitles/1ff", "/api/v1/channels/7/teletext/subtitles/910");
    INFO(path);

    const auto answer = served.get(path);

    REQUIRE(answer);
    CHECK(answer->status == 404);
    CHECK(rig.streams.opens == 0);
}

TEST_CASE("A sub-code past the last is unknown at once, with no channel opened and no wait, and the last one is looked for", "[delivery][teletext][routes]")
{
    Rig rig;
    Served served(rig.routes);

    for (const char* subcode : {"3f80", "4000", "8000", "ffff", "FFFF"}) {
        INFO("sub-code " << subcode);
        const auto answer = served.get(std::string("/api/v1/channels/7/teletext/110/") + subcode + "?wait=10000");
        REQUIRE(answer);
        CHECK(answer->status == 404);
        CHECK(answer->body == R"({"code":"teletext.page_unknown"})");
        CHECK(rig.streams.opens == 0);
    }

    const auto last = served.get("/api/v1/channels/7/teletext/110/3f7f");
    REQUIRE(last);
    CHECK(last->status == 404);
    CHECK(rig.streams.opens == 1);
}

TEST_CASE("A path that is no teletext route is not served and opens nothing", "[delivery][teletext][routes]")
{
    Rig rig;
    Served served(rig.routes);
    const auto path = GENERATE(as<std::string>{}, "/api/v1/channels//teletext", "/api/v1/channels/1234567890/teletext", "/api/v1/channels/7/teletext/");
    INFO(path);

    const auto answer = served.get(path);

    REQUIRE(answer);
    CHECK(answer->status == 404);
    CHECK(rig.streams.opens == 0);
}

TEST_CASE("A channel of nine digits that fits is asked for and one the line-up lacks is refused as unknown", "[delivery][teletext][routes]")
{
    Rig rig;
    Served served(rig.routes);

    const auto answer = served.get("/api/v1/channels/999999999/teletext");

    REQUIRE(answer);
    CHECK(answer->status == 404);
    CHECK(answer->body == R"({"code":"channel.unknown"})");
}

TEST_CASE("A refusal of the channel answers with the code and status the channel routes use", "[delivery][teletext][routes]")
{
    /// @brief A refusal of the channel and the answer it gets.
    struct Case {
        /// @brief The refusal of the opening.
        application::ChannelOpenError given;
        /// @brief The status of the answer.
        int status;
        /// @brief The code in the body.
        const char* code;
    };
    const auto each = GENERATE(Case{application::ChannelOpenError::unknown_channel, 404, "channel.unknown"},
        Case{application::ChannelOpenError::tuner_busy, 503, "tuner.busy"}, Case{application::ChannelOpenError::no_signal, 503, "tuner.no_signal"},
        Case{application::ChannelOpenError::failed, 503, "tuner.failed"}, Case{application::ChannelOpenError::plp_required, 503, "tuner.plp_required"},
        Case{application::ChannelOpenError::plp_unsupported, 503, "tuner.plp_unsupported"}, Case{application::ChannelOpenError::cancelled, 409, "tuner.cancelled"});
    Rig rig;
    rig.streams.refusal = each.given;
    Served served(rig.routes);

    const auto answer = served.get("/api/v1/channels/7/teletext");

    REQUIRE(answer);
    CHECK(answer->status == each.status);
    CHECK(answer->body == std::string(R"({"code":")") + each.code + R"("})");
}

TEST_CASE("A channel with no teletext, one the line-up lacks and a table at its limit are refused with their own codes", "[delivery][teletext][routes]")
{
    Rig rig;
    Served served(rig.routes);
    REQUIRE(served.get("/api/v1/channels/7/teletext")->status == 200);
    REQUIRE(served.get("/api/v1/channels/8/teletext")->status == 200);

    const auto limited = served.get("/api/v1/channels/9/teletext");
    const auto absent = served.get("/api/v1/channels/20/teletext");
    const auto unknown = served.get("/api/v1/channels/99/teletext");

    REQUIRE(unknown);
    CHECK(unknown->status == 404);
    CHECK(unknown->body == R"({"code":"channel.unknown"})");
    REQUIRE(limited);
    CHECK(limited->status == 503);
    CHECK(limited->body == R"({"code":"teletext.session_limit"})");
    REQUIRE(absent);
    CHECK(absent->status == 404);
    CHECK(absent->body == R"({"code":"teletext.absent"})");
}

TEST_CASE("A channel that cannot be opened because the table throws answers a failure and logs it", "[delivery][teletext][routes]")
{
    /// @brief Streams that throw as they open.
    struct Throwing final : application::ChannelStreams {
        /// @inheritdoc
        std::expected<std::unique_ptr<application::ChannelStream>, application::ChannelOpenError> open(std::uint32_t) override
        {
            throw std::runtime_error("fixture open failure");
        }
    };
    Throwing streams;
    const testing::FixedPids pids;
    const auto route_log = std::make_shared<testing::RecordingDiagnostics>();
    application::teletext::SilentSessionObserver observer;
    testing::RecordingDiagnostics sessions_diagnostics;
    const application::SystemSteadyClock clock;
    application::teletext::TeletextSessions sessions{streams, pids, clock, testing::limits(), observer, sessions_diagnostics};
    delivery::TeletextRoutes routes{sessions, route_log};
    Served served(routes);

    const auto answer = served.get("/api/v1/channels/7/teletext");

    REQUIRE(answer);
    CHECK(answer->status == 503);
    CHECK(answer->body == R"({"code":"tuner.failed"})");
    CHECK(text_of(*route_log).find("fixture open failure") != std::string::npos);
}

TEST_CASE("The routes are named for the log without the channel or the page", "[delivery][teletext][routes]")
{
    Rig rig;
    const auto named = [&rig](const std::string& path) {
        httplib::Request request;
        request.path = path;
        return rig.routes.log_route(request);
    };

    CHECK(named("/api/v1/channels/7/teletext").value_or("") == "/api/v1/channels/<n>/teletext");
    CHECK(named("/api/v1/channels/7/teletext/110").value_or("") == "/api/v1/channels/<n>/teletext/<page>");
    CHECK(named("/api/v1/channels/7/teletext/110/0001").value_or("") == "/api/v1/channels/<n>/teletext/<page>");
    CHECK(named("/api/v1/channels/7/teletext/events").value_or("") == "/api/v1/channels/<n>/teletext/events");
    CHECK(named("/api/v1/channels/7/teletext/subtitles/888").value_or("") == "/api/v1/channels/<n>/teletext/subtitles/<page>");
    CHECK_FALSE(named("/api/v1/channels/7/stream").has_value());
}

TEST_CASE("The event stream tells the pages stored and ends when the channel does", "[delivery][teletext][routes]")
{
    Rig rig;
    Served served(rig.routes);
    Listening listening(served, "/api/v1/channels/7/teletext/events");
    REQUIRE(testing::eventually([&] { return listening.collected.contains("event: open"); }));

    rig.streams.state_of(7)->push(testing::service_stream(pid));
    REQUIRE(testing::eventually([&] { return listening.collected.contains("event: page"); }));
    rig.streams.state_of(7)->end(application::StreamEnd::source_ended);

    REQUIRE(testing::eventually([&] { return listening.finished.load(); }));
    const std::string body = listening.collected.text();
    CHECK(body.find(R"("page":"110")") != std::string::npos);
    CHECK(body.find(R"("page":"111")") != std::string::npos);
    CHECK(listening.status == 200);
}

TEST_CASE("An idle event stream sends a keep-alive comment", "[delivery][teletext][routes]")
{
    Rig rig;
    Served served(rig.routes);
    Listening listening(served, "/api/v1/channels/7/teletext/events");

    REQUIRE(testing::eventually([&] { return listening.collected.contains(": keep-alive"); }));

    rig.streams.state_of(7)->end(application::StreamEnd::source_ended);
    REQUIRE(testing::eventually([&] { return listening.finished.load(); }));
}

TEST_CASE("The event stream of a refused channel is the refusal", "[delivery][teletext][routes]")
{
    Rig rig;
    Served served(rig.routes);

    const auto answer = served.get("/api/v1/channels/20/teletext/events");

    REQUIRE(answer);
    CHECK(answer->status == 404);
    CHECK(answer->body == R"({"code":"teletext.absent"})");
}

TEST_CASE("The subtitle stream gives each line with its time and ends with the channel", "[delivery][teletext][routes]")
{
    Rig rig;
    Served served(rig.routes);
    Listening listening(served, "/api/v1/channels/7/teletext/subtitles/888");
    REQUIRE(testing::eventually([&] { return listening.collected.contains("event: open"); }));

    rig.streams.state_of(7)->push(testing::subtitle_stream(pid));
    rig.streams.state_of(7)->end(application::StreamEnd::source_ended);

    REQUIRE(testing::eventually([&] { return listening.finished.load(); }));
    const std::string body = listening.collected.text();
    CHECK(body.find(R"("page":"888")") != std::string::npos);
    CHECK(body.find(R"({"start":90000,"duration":180000,"lines":["Hi"]})") != std::string::npos);
}

TEST_CASE("A subtitle page still showing when the channel ends is written out at the end", "[delivery][teletext][routes]")
{
    Rig rig;
    Served served(rig.routes);
    Listening listening(served, "/api/v1/channels/7/teletext/subtitles/888");
    REQUIRE(testing::eventually([&] { return listening.collected.contains("event: open"); }));
    const auto all = testing::subtitle_stream(pid);

    rig.streams.state_of(7)->push(std::vector<std::uint8_t>(all.begin(), all.begin() + 188));
    rig.streams.state_of(7)->end(application::StreamEnd::source_ended);

    REQUIRE(testing::eventually([&] { return listening.finished.load(); }));
    CHECK(listening.collected.text().find(R"("lines":["Hi"])") != std::string::npos);
}

TEST_CASE("The subtitle stream of another page never gives a cue and idles with comments", "[delivery][teletext][routes]")
{
    Rig rig;
    Served served(rig.routes);
    Listening listening(served, "/api/v1/channels/7/teletext/subtitles/777");
    REQUIRE(testing::eventually([&] { return listening.collected.contains("event: open"); }));

    rig.streams.state_of(7)->push(testing::subtitle_stream(pid));
    REQUIRE(testing::eventually([&] { return listening.collected.contains(": keep-alive"); }));
    rig.streams.state_of(7)->end(application::StreamEnd::source_ended);

    REQUIRE(testing::eventually([&] { return listening.finished.load(); }));
    CHECK(listening.collected.text().find("event: cue") == std::string::npos);
}

TEST_CASE("The subtitle stream of a refused channel is the refusal", "[delivery][teletext][routes]")
{
    Rig rig;
    Served served(rig.routes);

    const auto answer = served.get("/api/v1/channels/20/teletext/subtitles/888");

    REQUIRE(answer);
    CHECK(answer->status == 404);
    CHECK(answer->body == R"({"code":"teletext.absent"})");
}

TEST_CASE("The routes log at Debug without the channel names or the paths and need a diagnostics port", "[delivery][teletext][routes]")
{
    Rig rig;
    {
        Served served(rig.routes);
        REQUIRE(served.get("/api/v1/channels/7/teletext")->status == 200);
        REQUIRE(served.get("/api/v1/channels/20/teletext")->status == 404);
        REQUIRE(served.get("/api/v1/channels/99/teletext")->status == 404);
    }

    const std::string logged = text_of(*rig.route_log);
    CHECK(logged.find("Teletext of channel 7 was asked for") != std::string::npos);
    CHECK(logged.find("Teletext of channel 20 was refused: teletext.absent") != std::string::npos);
    CHECK(logged.find("Teletext of channel 99 was refused: channel.unknown") != std::string::npos);
    CHECK(logged.find("/api/") == std::string::npos);
    const qvn::testing::PreconditionTrap trap;
    CHECK_THROWS_AS(delivery::TeletextRoutes(rig.sessions, nullptr), qvn::testing::PreconditionViolation);
}

TEST_CASE("Streams past the limit are refused and a seat frees when the client leaves", "[delivery][teletext][routes][limits]")
{
    Rig rig(delivery::TeletextRouteTimes{2000ms, 50ms, 1, 4});
    Served served(rig.routes);
    auto first = std::make_unique<Listening>(served, "/api/v1/channels/7/teletext/events");
    REQUIRE(testing::eventually([&] { return first->collected.contains("event: open"); }));
    CHECK(rig.routes.streams_open() == 1);

    const auto events = served.get("/api/v1/channels/7/teletext/events");
    const auto subtitles = served.get("/api/v1/channels/7/teletext/subtitles/888");
    const auto list = served.get("/api/v1/channels/7/teletext");
    first->collected.leave();
    REQUIRE(testing::eventually([&] { return rig.routes.streams_open() == 0; }));
    Listening second(served, "/api/v1/channels/7/teletext/events");
    const bool seated = testing::eventually([&] { return second.collected.contains("event: open"); });
    rig.streams.state_of(7)->end(application::StreamEnd::source_ended);

    REQUIRE(events);
    CHECK(events->status == 503);
    CHECK(events->body == R"({"code":"teletext.busy"})");
    REQUIRE(subtitles);
    CHECK(subtitles->status == 503);
    CHECK(subtitles->body == R"({"code":"teletext.busy"})");
    REQUIRE(list);
    CHECK(list->status == 200);
    CHECK(seated);
}

TEST_CASE("A refused stream opens nothing and keeps no seat", "[delivery][teletext][routes][limits]")
{
    Rig rig(delivery::TeletextRouteTimes{2000ms, 50ms, 0, 4});
    Served served(rig.routes);

    const auto answer = served.get("/api/v1/channels/7/teletext/events");

    REQUIRE(answer);
    CHECK(answer->status == 503);
    CHECK(rig.streams.opens == 0);
    CHECK(rig.routes.streams_open() == 0);
}

TEST_CASE("Waits past the limit are refused, a request that does not wait is not, and the seat frees at the end", "[delivery][teletext][routes][limits]")
{
    Rig rig(delivery::TeletextRouteTimes{2000ms, 50ms, 4, 1});
    Served served(rig.routes);
    int first_status = 0;
    std::thread waiting([&] {
        const auto answer = served.get("/api/v1/channels/7/teletext/199?wait=2000");
        first_status = answer ? answer->status : -1;
    });
    REQUIRE(testing::eventually([&] { return rig.routes.waits_open() == 1 && rig.streams.opens == 1; }));

    const auto page = served.get("/api/v1/channels/7/teletext/199?wait=10");
    const auto list = served.get("/api/v1/channels/7/teletext?wait=100");
    const auto quick = served.get("/api/v1/channels/7/teletext/199");
    rig.streams.state_of(7)->end(application::StreamEnd::source_ended);
    waiting.join();
    const auto again = served.get("/api/v1/channels/7/teletext/199?wait=10");

    REQUIRE(page);
    CHECK(page->status == 503);
    CHECK(page->body == R"({"code":"teletext.busy"})");
    REQUIRE(list);
    CHECK(list->status == 503);
    REQUIRE(quick);
    CHECK(quick->status == 404);
    CHECK(quick->body == R"({"code":"teletext.page_unknown"})");
    CHECK(first_status == 404);
    REQUIRE(again);
    CHECK(again->status == 404);
    CHECK(again->body == R"({"code":"teletext.page_unknown"})");
    CHECK(rig.routes.waits_open() == 0);
}

TEST_CASE("A stream of a channel with no teletext is refused as absent even when every seat is taken", "[delivery][teletext][routes][limits]")
{
    Rig rig(delivery::TeletextRouteTimes{2000ms, 50ms, 0, 0});
    Served served(rig.routes);

    const auto events = served.get("/api/v1/channels/20/teletext/events");
    const auto subtitles = served.get("/api/v1/channels/20/teletext/subtitles/888");
    const auto page = served.get("/api/v1/channels/20/teletext/110?wait=100");
    const auto known = served.get("/api/v1/channels/7/teletext/events");

    REQUIRE(events);
    CHECK(events->status == 404);
    CHECK(events->body == R"({"code":"teletext.absent"})");
    REQUIRE(subtitles);
    CHECK(subtitles->status == 404);
    REQUIRE(page);
    CHECK(page->status == 404);
    REQUIRE(known);
    CHECK(known->status == 503);
    CHECK(known->body == R"({"code":"teletext.busy"})");
}

TEST_CASE("A stream opens with its first event at once on a channel that sends nothing", "[delivery][teletext][routes]")
{
    Rig rig(delivery::TeletextRouteTimes{2000ms, 10'000ms});
    Served served(rig.routes);

    // The wait for an event ends before the first keep-alive.
    Listening events(served, "/api/v1/channels/7/teletext/events");
    const bool events_open = testing::eventually([&] { return events.collected.contains("event: open"); });
    Listening subtitles(served, "/api/v1/channels/7/teletext/subtitles/888");
    const bool subtitles_open = testing::eventually([&] { return subtitles.collected.contains("event: open"); });
    rig.streams.state_of(7)->end(application::StreamEnd::source_ended);

    CHECK(events_open);
    CHECK(subtitles_open);
}

TEST_CASE("A request that waits for a channel to open too long is refused as opening", "[delivery][teletext][routes]")
{
    Rig rig(delivery::TeletextRouteTimes{2000ms, 50ms}, 10ms);
    Served served(rig.routes);
    rig.streams.hold(7);
    int first_status = 0;
    std::thread opening([&] {
        const auto answer = served.get("/api/v1/channels/7/teletext");
        first_status = answer ? answer->status : -1;
    });
    REQUIRE(testing::eventually([&] { return rig.streams.entered == 1; }));

    const auto second = served.get("/api/v1/channels/7/teletext");
    rig.streams.release(7);
    opening.join();

    REQUIRE(second);
    CHECK(second->status == 503);
    CHECK(second->body == R"({"code":"teletext.opening"})");
    CHECK(first_status == 200);
}

TEST_CASE("Every channel the shared cases refuse is a bad request on every route and opens nothing", "[delivery][teletext][routes][contract]")
{
    std::ifstream file(QVN_CONTRACT_DIR "/teletextCases.json");
    const auto refused = Json::parse(file).at("refusedChannels").get<std::vector<std::string>>();
    REQUIRE_FALSE(refused.empty());
    Rig rig;
    Served served(rig.routes);

    for (const auto& channel : refused) {
        for (const auto* tail : {"/teletext", "/teletext/110", "/teletext/events", "/teletext/subtitles/888"}) {
            INFO(channel << tail);
            const auto answer = served.get("/api/v1/channels/" + channel + tail);
            REQUIRE(answer);
            CHECK(answer->status == 400);
            CHECK(answer->body == R"({"code":"channel.invalid"})");
        }
    }
    CHECK(rig.streams.opens == 0);
}

TEST_CASE("A channel number that is not a channel number is a bad request on every route", "[delivery][teletext][routes]")
{
    Rig rig;
    Served served(rig.routes);
    const auto path = GENERATE(as<std::string>{}, "/api/v1/channels/99999999999/teletext", "/api/v1/channels/99999999999/teletext/110",
        "/api/v1/channels/99999999999/teletext/events", "/api/v1/channels/99999999999/teletext/subtitles/888",
        "/api/v1/channels/99999999999999999999/teletext");
    INFO(path);

    const auto answer = served.get(path);

    REQUIRE(answer);
    CHECK(answer->status == 400);
    CHECK(answer->body == R"({"code":"channel.invalid"})");
    CHECK(rig.streams.opens == 0);
}

TEST_CASE("The refusals a client causes are logged below warning and those of the device at warning", "[delivery][teletext][routes]")
{
    Rig rig;
    rig.route_log->take_from(application::DiagnosticLevel::warning);
    {
        Served served(rig.routes);
        REQUIRE(served.get("/api/v1/channels/99/teletext")->status == 404);
        rig.streams.refusal = application::ChannelOpenError::tuner_busy;
        REQUIRE(served.get("/api/v1/channels/7/teletext")->status == 503);
        rig.streams.refusal = application::ChannelOpenError::no_signal;
        REQUIRE(served.get("/api/v1/channels/7/teletext")->status == 503);
    }

    const std::string logged = text_of(*rig.route_log);
    CHECK(logged.find("teletext.absent") == std::string::npos);
    CHECK(logged.find("tuner.busy") == std::string::npos);
    CHECK(logged.find("tuner.no_signal") != std::string::npos);
}