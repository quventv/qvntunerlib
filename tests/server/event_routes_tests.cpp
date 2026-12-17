#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <system_error>
#include <thread>
#include <utility>
#include <variant>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <httplib.h>
#include <nlohmann/json.hpp>

#include "../support/event_log.hpp"
#include "../support/eventually.hpp"
#include "../support/scan_rounds.hpp"
#include "application/silent_diagnostics.hpp"
#include "delivery/native_api_doubles.hpp"
#include "delivery/native_api_frontend.hpp"
#include "fake_backend.hpp"
#include "memory_logos.hpp"
#include "qvntuner/server.hpp"
#include "server/event_routes.hpp"
#include "settable_lineup.hpp"

using namespace std::chrono_literals;
using namespace qvn;
using qvntuner::Server;
using qvntuner::ServerOptions;

namespace {

/// @brief The token of the server of the cases.
constexpr const char* token = "0123456789abcdef";

/// @brief Makes options for a server on loopback ports of the system's choice.
/// @param secret The token.
/// @return The options.
ServerOptions loopback(std::string secret = token)
{
    ServerOptions options;
    options.port = 0;
    options.api_port = 0;
    options.token = std::move(secret);
    return options;
}

/// @brief Makes a channel on a terrestrial carrier.
/// @param number The assigned number.
/// @return The channel.
application::Channel channel(std::uint32_t number)
{
    return application::Channel{application::NumberedService{application::ScannedService{1, 1, domain::ServiceId(7), std::nullopt, "Rete"}, number},
        std::make_shared<domain::TerrestrialMultiplex>(*domain::Frequency::from_hertz(546'000'000), 8'000'000, std::nullopt)};
}

/// @brief Makes the headers of an authorized request.
/// @param secret The token.
/// @return The headers.
httplib::Headers bearer(const std::string& secret = token) { return {{"Authorization", "Bearer " + secret}}; }

/// @brief Reads the shared cases.
/// @return The cases.
nlohmann::json cases()
{
    std::ifstream file(QVN_CONTRACT_DIR "/tunerCases.json");
    return nlohmann::json::parse(file);
}

/// @brief Reads an event stream on its own thread.
class Reader {
public:
    /// @brief Starts the read.
    /// @param port The port of the server.
    /// @param path The path of the stream.
    /// @param headers The headers of the request.
    Reader(std::uint16_t port, std::string path, httplib::Headers headers)
        : path_(path),
          thread_([this, port, path = std::move(path), headers = std::move(headers)] {
              httplib::Client client("127.0.0.1", port);
              client.set_read_timeout(5, 0);
              const auto answer = client.Get(path, headers, [this](const httplib::Response& response) {
                  const std::scoped_lock lock(mutex_);
                  content_type_ = response.get_header_value("Content-Type");
                  cache_control_ = response.get_header_value("Cache-Control");
                  return true;
              }, [this](const char* data, std::size_t size) {
                  const std::scoped_lock lock(mutex_);
                  body_.append(data, size);
                  return !closing_.load();
              });
              const std::scoped_lock lock(mutex_);
              status_ = answer ? answer->status : 0;
              done_ = true;
          })
    {
    }

    /// @brief Waits for the read to end.
    ~Reader() { thread_.join(); }

    /// @brief Gets what the stream has written so far.
    /// @return The body.
    [[nodiscard]] std::string body() const { const std::scoped_lock lock(mutex_); return body_; }
    /// @brief Tells whether the read ended.
    /// @return `true` when it did; otherwise `false`.
    [[nodiscard]] bool done() const { const std::scoped_lock lock(mutex_); return done_; }
    /// @brief Names the stream when it did not end.
    /// @return The path.
    [[nodiscard]] const std::string& path() const noexcept { return path_; }
    /// @brief Ends the read at the next chunk.
    void close() { closing_ = true; }
    /// @brief Gets the status of the answer.
    /// @return The status, or 0 when none came.
    [[nodiscard]] int status() const { const std::scoped_lock lock(mutex_); return status_; }
    /// @brief Gets the content type of the answer.
    /// @return The value.
    [[nodiscard]] std::string content_type() const { const std::scoped_lock lock(mutex_); return content_type_; }
    /// @brief Gets the cache control of the answer.
    /// @return The value.
    [[nodiscard]] std::string cache_control() const { const std::scoped_lock lock(mutex_); return cache_control_; }

private:
    /// @brief Guards the fields the thread writes.
    mutable std::mutex mutex_;
    /// @brief The content type of the answer.
    std::string content_type_;
    /// @brief The cache control of the answer.
    std::string cache_control_;
    /// @brief What the stream has written.
    std::string body_;
    /// @brief The status of the answer.
    int status_ = 0;
    /// @brief Whether the read ended.
    bool done_ = false;
    /// @brief Whether the read must end at the next chunk.
    std::atomic<bool> closing_{false};
    /// @brief The path of the stream.
    std::string path_;
    /// @brief The thread that reads.
    std::thread thread_;
};

/// @brief Waits for a stream to end.
/// @param reader The reader.
/// @return `true` when it ended in time; otherwise `false`.
bool ended(const Reader& reader)
{
    UNSCOPED_INFO("the stream of " << reader.path() << " did not end in time");
    return qvn::testing::eventually([&] { return reader.done(); });
}

/// @brief Tells whether a text holds a part.
/// @param text The text.
/// @param part The part.
/// @return `true` when it does; otherwise `false`.
bool contains(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

/// @brief Counts the times a part occurs in a text, without overlap.
/// @param text The text.
/// @param part The part.
/// @return The count.
std::size_t occurrences(const std::string& text, const std::string& part)
{
    std::size_t found = 0;
    for (auto at = text.find(part); at != std::string::npos; at = text.find(part, at + part.size())) { ++found; }
    return found;
}

/// @brief Tells whether a stream wrote a scan and, after it, a line-up.
/// @param body What the stream wrote.
/// @return `true` when it did; otherwise `false`.
bool scan_then_lineup(const std::string& body)
{
    const auto scan = body.find("event: scan\n");
    return scan != std::string::npos && body.find("event: lineup\n", scan) != std::string::npos;
}

/// @brief Finds an entry of the shared refusals by name.
/// @param name The name.
/// @return The entry.
nlohmann::json refusal_named(const std::string& name)
{
    for (const auto& entry : cases().at("eventRefusals")) {
        if (entry.at("name").get<std::string>() == name) { return entry; }
    }
    FAIL("The shared cases hold no refusal named " << name);
    return {};
}

} // namespace

TEST_CASE("Every event of the shared cases is written as the frame the cases state", "[server][events][contract]")
{
    using namespace qvntuner;
    const std::vector<Event> events{
        Event{7, ScanEvent{false, 3, 40, 12, ScanOutcome::none}},
        Event{8, ScanEvent{true, 40, 40, 315, ScanOutcome::completed}},
        Event{9, LineupEvent{LineupOrigin::scanned, 315}},
        Event{10, DeviceEvent{DeviceChange::removed, 1, DeviceState::removed}},
        Event{11, GuideUpdateEvent{GuideChange::refresh_finished, 8120, GuideRefreshOutcome::completed}},
        Event{12, GuideUpdateEvent{GuideChange::updated, 8121, GuideRefreshOutcome::none}},
        Event{13, LeaseEvent{LeaseChange::taken, 5, 0}},
        Event{14, TunerEvent{0, TunerUse::recording, 5}},
        Event{15, TunerEvent{0, TunerUse::free, std::nullopt}},
        Event{16, LaggedEvent{65}},
        Event{17, EndedEvent{EndReason::session_closed}}};
    const auto shared = cases().at("events");
    REQUIRE(shared.size() == events.size());
    for (std::size_t at = 0; at < events.size(); ++at) {
        INFO(shared[at].at("kind").get<std::string>());
        CHECK(server::EventRoutes::frame_of(events[at]) == shared[at].at("frame").get<std::string>());
    }
}

TEST_CASE("The handoff gives an event to the thread that takes it, and a closed one gives nothing", "[server][events]")
{
    server::EventHandoff handoff;
    CHECK_FALSE(handoff.take(5ms).has_value());
    std::thread giver([&] { handoff.deliver(qvntuner::Event{1, qvntuner::LaggedEvent{3}}); });
    const auto taken = handoff.take(5s);
    giver.join();
    REQUIRE(taken.has_value());
    CHECK(taken->sequence == 1);
    handoff.close();
    CHECK(handoff.closed());
    handoff.deliver(qvntuner::Event{2, qvntuner::LaggedEvent{1}});
    CHECK_FALSE(handoff.take(5ms).has_value());
}

TEST_CASE("A deliver that finds the slot full keeps the event in the slot until it is taken, and takes its own place after it", "[server][events]")
{
    server::EventHandoff handoff;
    handoff.deliver(qvntuner::Event{1, qvntuner::LaggedEvent{1}});
    std::atomic<bool> entered{false};
    std::thread giver([&] {
        entered = true;
        handoff.deliver(qvntuner::Event{2, qvntuner::LaggedEvent{2}});
    });
    REQUIRE(qvn::testing::eventually([&] { return entered.load(); }));
    // Over a full slot, the second would replace the first.
    const auto first = handoff.take(5s);
    const auto second = handoff.take(5s);
    giver.join();
    REQUIRE(first.has_value());
    REQUIRE(second.has_value());
    CHECK(first->sequence == 1);
    CHECK(second->sequence == 2);
}

TEST_CASE("A deliver that waits for the slot is released by close", "[server][events]")
{
    server::EventHandoff handoff;
    handoff.deliver(qvntuner::Event{1, qvntuner::LaggedEvent{1}});
    std::atomic<bool> entered{false};
    std::atomic<bool> returned{false};
    std::thread giver([&] {
        entered = true;
        handoff.deliver(qvntuner::Event{2, qvntuner::LaggedEvent{2}});
        returned = true;
    });
    REQUIRE(qvn::testing::eventually([&] { return entered.load(); }));
    handoff.close();
    giver.join();
    CHECK(returned.load());
    CHECK_FALSE(handoff.take(0ms).has_value());
}

TEST_CASE("The events are refused without the token, with a wrong one, on a host with none and for a kind that does not exist", "[server][events][contract]")
{
    const auto state = std::make_shared<testing::FakeBackendState>();
    auto session = testing::session_from(testing::dependencies_for(state, {channel(5)}));
    auto server = Server::start(session, loopback());
    REQUIRE(server);
    httplib::Client client("127.0.0.1", server->api_port());
    for (const auto& entry : cases().at("eventsAccess")) {
        INFO(entry.at("name").get<std::string>());
        std::optional<Server> configured;
        if (entry.contains("configuredToken")) { configured.emplace(Server::start(session, loopback(entry.at("configuredToken").get<std::string>())).value()); }
        httplib::Client asking("127.0.0.1", configured ? configured->api_port() : server->api_port());
        httplib::Headers headers;
        if (entry.contains("sent")) { headers.emplace("Authorization", entry.at("sent").get<std::string>()); }
        const auto answer = asking.Get(entry.at("path").get<std::string>(), headers);
        REQUIRE(answer);
        CHECK(answer->status == entry.at("status").get<int>());
        CHECK(answer->body == entry.at("body").get<std::string>());
    }
    for (const auto& entry : cases().at("eventRefusals")) {
        // The cases below play the two that need streams.
        if (entry.contains("openStreamsBefore")) { continue; }
        INFO(entry.at("name").get<std::string>());
        const auto answer = client.Get(entry.at("path").get<std::string>(), bearer());
        REQUIRE(answer);
        CHECK(answer->status == entry.at("status").get<int>());
        CHECK(answer->body == entry.at("body").get<std::string>());
    }
}

TEST_CASE("A stream tells the kinds it was asked for, as they happen, and ends with the server", "[server][events]")
{
    const auto state = std::make_shared<testing::FakeBackendState>();
    auto session = testing::session_from(testing::dependencies_for(state, {channel(5)}));
    auto server = std::make_optional(Server::start(session, loopback()).value());
    const auto port = server->api_port();
    {
        Reader reader(port, "/api/v1/events?kinds=lease", bearer());
        REQUIRE(qvn::testing::eventually([&] { return contains(reader.body(), "event: open"); }));
        CHECK(reader.content_type() == "text/event-stream");
        CHECK(reader.cache_control() == "no-store");
        auto lease = session.take_recording(5);
        REQUIRE(lease);
        REQUIRE(qvn::testing::eventually([&] { return contains(reader.body(), R"("change":"taken","channel":5)"); }));
        REQUIRE(lease->release());
        REQUIRE(qvn::testing::eventually([&] { return contains(reader.body(), R"("change":"released","channel":5)"); }));
        const auto body = reader.body();
        CHECK_FALSE(contains(body, "event: tuner"));
        CHECK_FALSE(contains(body, "event: scan"));
        CHECK_FALSE(contains(body, "event: lagged"));
        CHECK(contains(body, "event: lease\nid: 1\n"));
        CHECK(contains(body, "event: lease\nid: 2\n"));
        server.reset();
        REQUIRE(ended(reader));
    }
}

TEST_CASE("A stream past the limit is refused with the code of a busy stream, and the others end with the bus", "[server][events]")
{
    const auto diagnostics = std::make_shared<application::SilentDiagnostics>();
    session::SessionEventBus bus(diagnostics, 64, 64);
    testing::SettableGuide guide;
    testing::SettableLineup lineup;
    testing::ScriptedScans scans;
    testing::SettableDevices devices;
    application::DisabledRecordingLeases recordings;
    application::SignalBoard signal(1);
    auto routes = std::make_shared<server::EventRoutes>(bus, diagnostics, 2);
    const auto logos = testing::memory_logos();
    delivery::NativeApiFrontend api(guide, lineup, logos, delivery::ScanDesk(scans), recordings, token, signal, devices, diagnostics,
        delivery::NativeApiFrontend::default_signal_pace, {}, delivery::NativeApiFrontend::RouteGroups{routes});
    const auto port = api.start("127.0.0.1", 0).value();
    std::vector<std::unique_ptr<Reader>> readers;
    for (unsigned stream = 0; stream < 2; ++stream) {
        readers.push_back(std::make_unique<Reader>(port, "/api/v1/events", bearer()));
        REQUIRE(qvn::testing::eventually([&] { return contains(readers.back()->body(), "event: open"); }));
    }
    httplib::Client client("127.0.0.1", port);
    const auto third = client.Get("/api/v1/events", bearer());
    REQUIRE(third);
    CHECK(third->status == 503);
    CHECK(third->body == R"({"code":"events.busy"})");
    bus.close();
    for (const auto& reader : readers) {
        REQUIRE(ended(*reader));
        CHECK(contains(reader->body(), "event: ended\nid: 1\ndata: {\"reason\":\"session_closed\"}"));
    }
}

TEST_CASE("Closing the routes ends the streams that are open and refuses a new one", "[server][events]")
{
    const auto diagnostics = std::make_shared<application::SilentDiagnostics>();
    session::SessionEventBus bus(diagnostics, 64, 64);
    testing::SettableGuide guide;
    testing::SettableLineup lineup;
    testing::ScriptedScans scans;
    testing::SettableDevices devices;
    application::DisabledRecordingLeases recordings;
    application::SignalBoard signal(1);
    auto routes = std::make_shared<server::EventRoutes>(bus, diagnostics);
    const auto logos = testing::memory_logos();
    delivery::NativeApiFrontend api(guide, lineup, logos, delivery::ScanDesk(scans), recordings, token, signal, devices, diagnostics,
        delivery::NativeApiFrontend::default_signal_pace, {}, delivery::NativeApiFrontend::RouteGroups{routes});
    const auto port = api.start("127.0.0.1", 0).value();
    Reader reader(port, "/api/v1/events", bearer());
    REQUIRE(qvn::testing::eventually([&] { return contains(reader.body(), "event: open"); }));
    routes->close();
    REQUIRE(ended(reader));
    httplib::Client client("127.0.0.1", port);
    const auto after = client.Get("/api/v1/events", bearer());
    REQUIRE(after);
    CHECK(after->status == 503);
}

TEST_CASE("The streams of a running server hear the scan of their session and then its line-up, and one that closes leaves the other served", "[server][events][wake]")
{
    const auto state = std::make_shared<testing::FakeBackendState>();
    testing::ScanRounds rounds(state);
    auto session = testing::session_from(testing::dependencies_for(state));
    auto server = std::make_optional(Server::start(session, loopback()).value());
    const auto port = server->api_port();
    Reader leaving(port, "/api/v1/events", bearer());
    Reader staying(port, "/api/v1/events", bearer());
    REQUIRE(qvn::testing::eventually([&] { return contains(leaving.body(), "event: open") && contains(staying.body(), "event: open"); }));
    httplib::Client client("127.0.0.1", port);
    const auto start = [&] {
        const auto answer = client.Post("/api/v1/scan", bearer(), R"({"plan":"one"})", "application/json");
        REQUIRE(answer);
        REQUIRE(answer->status == 202);
    };
    REQUIRE(rounds.until_heard(session, start, [&] { return scan_then_lineup(leaving.body()) && scan_then_lineup(staying.body()); }));

    leaving.close();
    const auto heard = occurrences(staying.body(), "event: scan\n");
    REQUIRE(rounds.until_heard(session, start, [&] { return occurrences(staying.body(), "event: scan\n") > heard && leaving.done(); }));
    CHECK_FALSE(staying.done());
    server.reset();
    REQUIRE(ended(staying));
}

TEST_CASE("The ninth stream of a server with the default limit is refused as the shared case says", "[server][events][contract]")
{
    const auto entry = refusal_named("the ninth stream");
    const auto state = std::make_shared<testing::FakeBackendState>();
    auto session = testing::session_from(testing::dependencies_for(state, {channel(5)}));
    auto server = std::make_optional(Server::start(session, loopback()).value());
    std::vector<std::unique_ptr<Reader>> readers;
    for (int stream = 0; stream < entry.at("openStreamsBefore").get<int>(); ++stream) {
        readers.push_back(std::make_unique<Reader>(server->api_port(), "/api/v1/events", bearer()));
        REQUIRE(qvn::testing::eventually([&] { return contains(readers.back()->body(), "event: open"); }));
    }
    httplib::Client client("127.0.0.1", server->api_port());
    const auto refused = client.Get(entry.at("path").get<std::string>(), bearer());
    REQUIRE(refused);
    CHECK(refused->status == entry.at("status").get<int>());
    CHECK(refused->body == entry.at("body").get<std::string>());
    server.reset();
    for (const auto& reader : readers) { REQUIRE(ended(*reader)); }
}

TEST_CASE("The 65th subscription of a session that holds 57 of the SDK and 7 streams is refused as the shared case says", "[server][events][contract]")
{
    const auto entry = refusal_named("the 65th subscription of a session that holds 57 of the SDK and 7 streams");
    const auto state = std::make_shared<testing::FakeBackendState>();
    auto session = testing::session_from(testing::dependencies_for(state, {channel(5)}));
    auto server = std::make_optional(Server::start(session, loopback()).value());
    std::vector<qvntuner::Subscription> held;
    for (int each = 0; each < entry.at("sdkSubscriptionsBefore").get<int>(); ++each) {
        auto made = session.subscribe(std::make_shared<qvn::testing::EventLog>());
        REQUIRE(made.has_value());
        held.push_back(std::move(*made));
    }
    std::vector<std::unique_ptr<Reader>> readers;
    for (int stream = 0; stream < entry.at("openStreamsBefore").get<int>(); ++stream) {
        readers.push_back(std::make_unique<Reader>(server->api_port(), "/api/v1/events", bearer()));
        REQUIRE(qvn::testing::eventually([&] { return contains(readers.back()->body(), "event: open"); }));
    }
    httplib::Client client("127.0.0.1", server->api_port());
    const auto refused = client.Get(entry.at("path").get<std::string>(), bearer());
    REQUIRE(refused);
    CHECK(refused->status == entry.at("status").get<int>());
    CHECK(refused->body == entry.at("body").get<std::string>());
    // After one subscription leaves, another is served.
    held.pop_back();
    Reader again(server->api_port(), "/api/v1/events", bearer());
    CHECK(qvn::testing::eventually([&] { return contains(again.body(), "event: open"); }));
    server.reset();
    for (const auto& reader : readers) { REQUIRE(ended(*reader)); }
    REQUIRE(ended(again));
}

TEST_CASE("With nothing to tell a stream writes a comment line at the pace of the keep-alive", "[server][events]")
{
    const auto diagnostics = std::make_shared<application::SilentDiagnostics>();
    session::SessionEventBus bus(diagnostics, 64, 64);
    testing::SettableGuide guide;
    testing::SettableLineup lineup;
    testing::ScriptedScans scans;
    testing::SettableDevices devices;
    application::DisabledRecordingLeases recordings;
    application::SignalBoard signal(1);
    auto routes = std::make_shared<server::EventRoutes>(bus, diagnostics, 2, 30ms);
    const auto logos = testing::memory_logos();
    delivery::NativeApiFrontend api(guide, lineup, logos, delivery::ScanDesk(scans), recordings, token, signal, devices, diagnostics,
        delivery::NativeApiFrontend::default_signal_pace, {}, delivery::NativeApiFrontend::RouteGroups{routes});
    const auto port = api.start("127.0.0.1", 0).value();
    Reader reader(port, "/api/v1/events", bearer());
    REQUIRE(qvn::testing::eventually([&] { return occurrences(reader.body(), ": keep-alive\n\n") >= 2; }));
    routes->close();
    REQUIRE(ended(reader));
}

TEST_CASE("A stream whose client left gives its place back, so the next client is served at the limit", "[server][events]")
{
    const auto diagnostics = std::make_shared<application::SilentDiagnostics>();
    session::SessionEventBus bus(diagnostics, 64, 64);
    testing::SettableGuide guide;
    testing::SettableLineup lineup;
    testing::ScriptedScans scans;
    testing::SettableDevices devices;
    application::DisabledRecordingLeases recordings;
    application::SignalBoard signal(1);
    auto routes = std::make_shared<server::EventRoutes>(bus, diagnostics, 1);
    const auto logos = testing::memory_logos();
    delivery::NativeApiFrontend api(guide, lineup, logos, delivery::ScanDesk(scans), recordings, token, signal, devices, diagnostics,
        delivery::NativeApiFrontend::default_signal_pace, {}, delivery::NativeApiFrontend::RouteGroups{routes});
    const auto port = api.start("127.0.0.1", 0).value();
    Reader leaving(port, "/api/v1/events", bearer());
    REQUIRE(qvn::testing::eventually([&] { return contains(leaving.body(), "event: open"); }));
    httplib::Client client("127.0.0.1", port);
    const auto refused = client.Get("/api/v1/events", bearer());
    REQUIRE(refused);
    CHECK(refused->status == 503);
    leaving.close();
    // The client is gone at the next chunk.
    REQUIRE(qvn::testing::eventually([&] {
        bus.publish(qvntuner::Event{0, qvntuner::LeaseEvent{qvntuner::LeaseChange::taken, 5, 0}});
        return leaving.done() && bus.subscriptions() == 0;
    }));
    Reader next(port, "/api/v1/events", bearer());
    CHECK(qvn::testing::eventually([&] { return contains(next.body(), "event: open"); }));
    routes->close();
    REQUIRE(ended(next));
}

TEST_CASE("A client that stops reading is cut at the write deadline and gives its place back", "[server][events]")
{
    const auto diagnostics = std::make_shared<application::SilentDiagnostics>();
    session::SessionEventBus bus(diagnostics, 64, 64);
    testing::SettableGuide guide;
    testing::SettableLineup lineup;
    testing::ScriptedScans scans;
    testing::SettableDevices devices;
    application::DisabledRecordingLeases recordings;
    application::SignalBoard signal(1);
    auto routes = std::make_shared<server::EventRoutes>(bus, diagnostics, 1);
    const auto logos = testing::memory_logos();
    delivery::NativeApiFrontend api(guide, lineup, logos, delivery::ScanDesk(scans), recordings, token, signal, devices, diagnostics,
        delivery::NativeApiFrontend::default_signal_pace, {}, delivery::NativeApiFrontend::RouteGroups{routes});
    api.set_times({2000ms, 100ms, 2000ms});
    const auto port = api.start("127.0.0.1", 0).value();

    // The client reads nothing after the first bytes,
    // and takes the smallest receive buffer.
    std::promise<void> let_go;
    const auto held = let_go.get_future().share();
    std::atomic<bool> opened{false};
    std::jthread stalled([&] {
        httplib::Client client("127.0.0.1", port);
        client.set_socket_options([](auto descriptor) {
            const int smallest = 1;
            setsockopt(descriptor, SOL_SOCKET, SO_RCVBUF, reinterpret_cast<const char*>(&smallest), sizeof smallest);
        });
        static_cast<void>(client.Get("/api/v1/events", bearer(), [](const httplib::Response&) { return true; }, [&](const char*, std::size_t) {
            opened = true;
            held.wait();
            return true;
        }));
    });
    // Declared after the thread, so it runs first at exit.
    /// @brief Lets the stalled client go once, at the latest at the end of the case.
    struct LetGo {
        /// @brief The promise the client waits on.
        std::promise<void>& promise;
        /// @brief Whether the client was let go.
        bool done = false;
        /// @brief Lets the client go.
        void now() { if (!done) { done = true; promise.set_value(); } }
        ~LetGo() { now(); }
    } release{let_go};
    REQUIRE(qvn::testing::eventually([&] { return opened.load(); }));
    CHECK(bus.subscriptions() == 1);

    // Full buffers block the writer until its deadline.
    const auto released = qvn::testing::eventually([&] {
        for (std::uint32_t channel = 1; channel <= 500; ++channel) { bus.publish(qvntuner::Event{0, qvntuner::LeaseEvent{qvntuner::LeaseChange::taken, channel, 0}}); }
        return bus.subscriptions() == 0;
    }, 30s);
    release.now();
    stalled.join();
    REQUIRE(released);

    Reader next(port, "/api/v1/events", bearer());
    CHECK(qvn::testing::eventually([&] { return contains(next.body(), "event: open"); }));
    routes->close();
    REQUIRE(ended(next));
}

TEST_CASE("A refused thread for a subscription leaves the place of the stream free", "[server][events]")
{
    const auto diagnostics = std::make_shared<application::SilentDiagnostics>();
    std::atomic<bool> refuse{true};
    const application::ThreadLauncher flaky = [&refuse](std::function<void()> body) -> std::thread {
        if (refuse.load()) { throw std::system_error(std::make_error_code(std::errc::resource_unavailable_try_again)); }
        return application::launch_system_thread(std::move(body));
    };
    session::SessionEventBus bus(diagnostics, 64, 64, flaky);
    testing::SettableGuide guide;
    testing::SettableLineup lineup;
    testing::ScriptedScans scans;
    testing::SettableDevices devices;
    application::DisabledRecordingLeases recordings;
    application::SignalBoard signal(1);
    auto routes = std::make_shared<server::EventRoutes>(bus, diagnostics, 1);
    const auto logos = testing::memory_logos();
    delivery::NativeApiFrontend api(guide, lineup, logos, delivery::ScanDesk(scans), recordings, token, signal, devices, diagnostics,
        delivery::NativeApiFrontend::default_signal_pace, {}, delivery::NativeApiFrontend::RouteGroups{routes});
    const auto port = api.start("127.0.0.1", 0).value();
    httplib::Client client("127.0.0.1", port);
    for (int attempt = 0; attempt < 3; ++attempt) {
        const auto refused = client.Get("/api/v1/events", bearer());
        REQUIRE(refused);
        CHECK(refused->status == 503);
    }
    refuse = false;
    Reader served(port, "/api/v1/events", bearer());
    CHECK(qvn::testing::eventually([&] { return contains(served.body(), "event: open"); }));
    routes->close();
    REQUIRE(ended(served));
}

TEST_CASE("A client that takes nothing is told how many events it lost and then goes on", "[server][events]")
{
    const auto diagnostics = std::make_shared<application::SilentDiagnostics>();
    session::SessionEventBus bus(diagnostics, 4, 4);
    const auto handoff = std::make_shared<server::EventHandoff>();
    const auto subscription = bus.subscribe(handoff, {});
    REQUIRE(subscription.has_value());
    for (std::uint32_t channel = 1; channel <= 40; ++channel) { bus.publish(qvntuner::Event{0, qvntuner::LeaseEvent{qvntuner::LeaseChange::taken, channel, 0}}); }
    std::uint64_t told = 0;
    std::uint64_t missed = 0;
    bool lagged = false;
    for (int round = 0; round < 60 && !lagged; ++round) {
        const auto event = handoff->take(5s);
        REQUIRE(event.has_value());
        if (const auto* gap = std::get_if<qvntuner::LaggedEvent>(&event->body)) {
            lagged = true;
            missed = gap->missed;
        } else {
            ++told;
        }
    }
    REQUIRE(lagged);
    CHECK(missed > 0);
    CHECK(told + missed <= 40);
    bus.publish(qvntuner::Event{0, qvntuner::LeaseEvent{qvntuner::LeaseChange::released, 99, 0}});
    for (;;) {
        const auto next = handoff->take(5s);
        REQUIRE(next.has_value());
        if (const auto* lease = std::get_if<qvntuner::LeaseEvent>(&next->body); lease != nullptr && lease->channel == 99) { break; }
    }
}

TEST_CASE("Two producers racing for the slot of the handoff lose no event, repeat none and keep the order of each", "[server][events]")
{
    constexpr std::uint64_t each = 300;
    server::EventHandoff handoff;
    std::vector<std::uint64_t> taken;
    {
        std::jthread first([&] { for (std::uint64_t at = 0; at < each; ++at) { handoff.deliver(qvntuner::Event{at, qvntuner::LaggedEvent{at}}); } });
        std::jthread second([&] { for (std::uint64_t at = 0; at < each; ++at) { handoff.deliver(qvntuner::Event{1000 + at, qvntuner::LaggedEvent{at}}); } });
        while (taken.size() < 2 * each) {
            const auto event = handoff.take(5s);
            if (!event) { break; }
            taken.push_back(event->sequence);
        }
    }

    REQUIRE(taken.size() == 2 * each);
    std::vector<std::uint64_t> low;
    std::vector<std::uint64_t> high;
    for (const auto sequence : taken) { (sequence < 1000 ? low : high).push_back(sequence); }
    CHECK(low.size() == each);
    CHECK(high.size() == each);
    // Strictly ascending: in order, and none twice.
    CHECK(std::ranges::adjacent_find(low, std::ranges::greater_equal{}) == low.end());
    CHECK(std::ranges::adjacent_find(high, std::ranges::greater_equal{}) == high.end());
}

TEST_CASE("A list of kinds that is not exactly the grammar is refused, whatever the case, the blanks and the commas", "[server][events]")
{
    const auto state = std::make_shared<testing::FakeBackendState>();
    auto session = testing::session_from(testing::dependencies_for(state, {channel(5)}));
    auto server = Server::start(session, loopback());
    REQUIRE(server);
    httplib::Client client("127.0.0.1", server->api_port());

    for (const char* list : {"SCAN", "Scan", "scan,", ",scan", "scan,,tuner", "scan,%20tuner", "scan%20", "%20scan", "scan;tuner", "scan,scan,weather"}) {
        INFO("kinds " << list);
        const auto answer = client.Get(std::string("/api/v1/events?kinds=") + list, bearer());
        REQUIRE(answer);
        CHECK(answer->status == 400);
        CHECK(answer->body == R"({"code":"events.invalid"})");
    }
}

TEST_CASE("A kind named twice in one list is served once, with one frame for each change", "[server][events]")
{
    const auto state = std::make_shared<testing::FakeBackendState>();
    auto session = testing::session_from(testing::dependencies_for(state, {channel(5)}));
    auto server = std::make_optional(Server::start(session, loopback()).value());
    {
        Reader reader(server->api_port(), "/api/v1/events?kinds=lease,lease", bearer());
        REQUIRE(qvn::testing::eventually([&] { return contains(reader.body(), "event: open"); }));
        auto lease = session.take_recording(5);
        REQUIRE(lease);
        REQUIRE(qvn::testing::eventually([&] { return contains(reader.body(), R"("change":"taken","channel":5)"); }));
        REQUIRE(lease->release());
        REQUIRE(qvn::testing::eventually([&] { return contains(reader.body(), R"("change":"released","channel":5)"); }));

        CHECK(occurrences(reader.body(), "event: lease\n") == 2);
        server.reset();
        REQUIRE(ended(reader));
    }
}