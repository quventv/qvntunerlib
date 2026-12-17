#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <memory>
#include <span>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

#include "../support/logo_images.hpp"
#include "../support/precondition_trap.hpp"
#include "../support/recording_diagnostics.hpp"
#include "application/silent_diagnostics.hpp"
#include "delivery/logo_routes.hpp"
#include "delivery/native_api_frontend.hpp"
#include "delivery/service_routes.hpp"
#include "loopback_http_peer.hpp"
#include "native_api_doubles.hpp"
#include "resettable_logos.hpp"
#include "settable_lineup.hpp"

using namespace qvn;
using namespace std::chrono_literals;
using application::NumberedService;
using application::ScannedService;
using domain::ServiceId;

namespace {

/// @brief The token the frontend is configured with.
constexpr const char* secret = "0123456789abcdef0123";

/// @brief Makes a PNG image of a size.
/// @param size The size in bytes.
/// @return The image.
std::string png(std::size_t size = 40) { return qvn::testing::logo_text(qvn::testing::LogoImage::png, size, 'x'); }
/// @brief Makes a JPEG image of a size.
/// @param size The size in bytes.
/// @return The image.
std::string jpeg(std::size_t size = 40) { return qvn::testing::logo_text(qvn::testing::LogoImage::jpeg, size, 'y'); }

/// @brief Serves the logo routes over a frontend on a free port.
struct Served {
    /// @brief Starts the frontend.
    /// @param token The token the frontend is configured with, or empty.
    /// @param read_bound How long the frontend waits for the rest of a request.
    /// @param written Takes the lines the routes write.
    explicit Served(std::string token = secret, std::chrono::milliseconds read_bound = 2000ms,
        std::shared_ptr<application::Diagnostics> written = std::make_shared<application::SilentDiagnostics>())
        : signal(1), api(guide, lineup, logos, scans, recordings, std::move(token), signal, devices, written,
              delivery::NativeApiFrontend::default_signal_pace, {},
              delivery::NativeApiFrontend::RouteGroups{std::make_shared<delivery::ServiceRoutes>(lineup, logos, written),
                  std::make_shared<delivery::LogoRoutes>(lineup, logos, written)})
    {
        api.set_times(delivery::FrontendTimes{read_bound, 10000ms, 2000ms});
        reset();
        port = api.start("127.0.0.1", 0).value();
    }

    /// @brief Makes the server as a case finds it: two channels and no logo.
    void reset()
    {
        logos.reset();
        const std::scoped_lock lock(lineup.mutex);
        lineup.listed = {NumberedService{ScannedService{8572, 203, ServiceId(1551), std::nullopt, "Rai 1"}, 1},
            NumberedService{ScannedService{8572, 203, ServiceId(1552), std::nullopt, "Rai 2"}, 2}};
    }

    /// @brief Makes a client of the frontend.
    /// @return The client.
    [[nodiscard]] httplib::Client client() const
    {
        httplib::Client connection("127.0.0.1", port);
        connection.set_read_timeout(5, 0);
        connection.set_write_timeout(5, 0);
        return connection;
    }

    /// @brief Makes the headers of an authorized request.
    /// @return The headers.
    [[nodiscard]] static httplib::Headers authorized() { return {{"Authorization", std::string("Bearer ") + secret}}; }

    /// @brief The guide the frontend reads.
    testing::SettableGuide guide;
    /// @brief The logo archive under test.
    testing::ResettableLogos logos;
    /// @brief The line-up the frontend reads.
    testing::SettableLineup lineup;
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

/// @brief The address of the logo of the first channel.
constexpr const char* logo_path = "/api/v1/channels/1/logo";

/// @brief Gets the server of the file, made once for the cases of a process and as new for each.
/// @return The server.
Served& fresh()
{
    static Served shared;
    shared.reset();
    return shared;
}

/// @brief Sends one raw request on its own connection and reads the answer.
/// @param port The port of the frontend.
/// @param head The request line and the headers, without the blank line that ends them.
/// @param body The bytes that follow the headers.
/// @return Everything the server wrote before it closed or fell silent.
std::string raw_exchange(std::uint16_t port, const std::string& head, const std::string& body)
{
    qvn::testing::LoopbackHttpPeer peer(port);
    REQUIRE(peer.connected());
    REQUIRE(peer.send(head + "\r\nHost: localhost\r\nConnection: close\r\n\r\n" + body));
    return peer.read(std::chrono::seconds(2));
}

/// @brief Writes a logo to the first channel after proving the server held none, which a reset that leaves a logo behind would fail.
/// @param served The server of the case.
void write_to_a_clean_archive(Served& served)
{
    auto client = served.client();
    const auto identity = domain::ServiceIdentity{8572, 203, ServiceId(1551)};
    REQUIRE_FALSE(served.logos.info(identity).has_value());
    CHECK(client.Get(logo_path)->status == 404);
    REQUIRE(client.Put(logo_path, Served::authorized(), png(60), "image/png")->status == 200);
    CHECK(served.logos.info(identity)->size == 60);
}

/// @brief Reads the shared cases of the logo routes.
/// @return The document of `tests/contract/logoCases.json`.
nlohmann::json logo_cases()
{
    std::ifstream file(QVN_CONTRACT_DIR "/logoCases.json");
    return nlohmann::json::parse(file);
}

/// @brief Turns the hexadecimal text of a case into bytes; a question mark stands for any byte and becomes zero.
/// @param hex Pairs of hexadecimal digits.
/// @return The bytes as text.
std::string bytes_of(const std::string& hex)
{
    std::string bytes;
    for (std::size_t at = 0; at + 1 < hex.size(); at += 2) {
        const auto pair = hex.substr(at, 2);
        bytes.push_back(pair == "??" ? '\0' : static_cast<char>(std::stoi(pair, nullptr, 16)));
    }
    return bytes;
}

/// @brief Puts the version a server gave in the place of the example version of a case.
/// @param text The text of a case, which holds `"version":"` and thirty-two digits.
/// @param version The version the server gave.
/// @return The text with the version replaced.
std::string with_version(std::string text, const std::string& version)
{
    const std::string marker = "\"version\":\"";
    const auto at = text.find(marker);
    REQUIRE(at != std::string::npos);
    text.replace(at + marker.size(), version.size(), version);
    return text;
}

/// @brief Fills the archive with the logos of other services, so that it holds as many as it may.
/// @param served The server of the case.
/// @param count How many logos.
void fill_archive(Served& served, std::size_t count)
{
    const auto image = png();
    const auto bytes = std::as_bytes(std::span(image));
    for (std::size_t at = 0; at < count; ++at) {
        const domain::ServiceIdentity other{static_cast<std::uint16_t>(at / 1024), static_cast<std::uint16_t>(at % 1024), ServiceId(1)};
        REQUIRE(served.logos.set(other, bytes).has_value());
    }
}

} // namespace

TEST_CASE("A logo is set with the token and served to anyone with its validators", "[delivery][logo]")
{
    auto& served = fresh();
    auto client = served.client();
    const auto image = png(300);

    const auto put = client.Put(logo_path, Served::authorized(), image, "application/octet-stream");
    REQUIRE(put);
    REQUIRE(put->status == 200);
    const auto stored = nlohmann::json::parse(put->body);
    CHECK(stored.at("contentType") == "image/png");
    CHECK(stored.at("size") == 300);
    const std::string version = stored.at("version");
    CHECK(version.size() == 32);

    const auto get = client.Get(logo_path);
    REQUIRE(get);
    CHECK(get->status == 200);
    CHECK(get->body == image);
    CHECK(get->get_header_value("Content-Type") == "image/png");
    CHECK(get->get_header_value("ETag") == "\"" + version + "\"");
    CHECK(get->get_header_value("Cache-Control") == "no-cache");
    CHECK(get->get_header_value("X-Content-Type-Options") == "nosniff");
}

TEST_CASE("A cache asks again at every use, and a new image changes the tag, so the old tag no longer gives 304", "[delivery][logo]")
{
    auto& served = fresh();
    auto client = served.client();
    const auto first = nlohmann::json::parse(client.Put(logo_path, Served::authorized(), png(80), "image/png")->body).at("version").get<std::string>();
    const auto read = client.Get(logo_path);
    REQUIRE(read);
    CHECK(read->get_header_value("Cache-Control") == "no-cache");
    const auto unchanged = client.Get(logo_path, httplib::Headers{{"If-None-Match", "\"" + first + "\""}});
    REQUIRE(unchanged);
    CHECK(unchanged->status == 304);
    CHECK(unchanged->get_header_value("Cache-Control") == "no-cache");

    const auto replaced = client.Put(logo_path, Served::authorized(), jpeg(90), "image/jpeg");
    REQUIRE(replaced);
    const auto second = nlohmann::json::parse(replaced->body).at("version").get<std::string>();
    REQUIRE(second != first);
    const auto stale = client.Get(logo_path, httplib::Headers{{"If-None-Match", "\"" + first + "\""}});
    REQUIRE(stale);
    CHECK(stale->status == 200);
    CHECK(stale->get_header_value("ETag") == "\"" + second + "\"");
    CHECK(stale->get_header_value("Content-Type") == "image/jpeg");
    CHECK(stale->body == jpeg(90));
    const auto current = client.Get(logo_path, httplib::Headers{{"If-None-Match", "\"" + second + "\""}});
    REQUIRE(current);
    CHECK(current->status == 304);

    REQUIRE(client.Delete(logo_path, Served::authorized())->status == 204);
    const auto gone = client.Get(logo_path, httplib::Headers{{"If-None-Match", "\"" + second + "\""}});
    REQUIRE(gone);
    CHECK(gone->status == 404);
}

TEST_CASE("A logo the archive refuses is a line at debug level and never above it", "[delivery][logo][logging]")
{
    const auto written = std::make_shared<qvn::testing::RecordingDiagnostics>();
    Served served(secret, 2000ms, written);
    auto client = served.client();

    CHECK(client.Put(logo_path, Served::authorized(), "<svg/>", "image/png")->status == 415);
    CHECK(client.Put(logo_path, Served::authorized(), "", "image/png")->status == 413);

    using application::DiagnosticLevel;
    CHECK(written->count(DiagnosticLevel::debug, "logo.refused") == 2);
    CHECK(written->count(DiagnosticLevel::info, "logo.refused") == 0);
    CHECK(written->count(DiagnosticLevel::warning) == 0);
    CHECK(written->count(DiagnosticLevel::error) == 0);
}

TEST_CASE("A conditional read answers 304 with no body for the tag it holds, in any of its forms", "[delivery][logo]")
{
    auto& served = fresh();
    auto client = served.client();
    const auto stored = nlohmann::json::parse(client.Put(logo_path, Served::authorized(), png(), "image/png")->body);
    const std::string tag = "\"" + stored.at("version").get<std::string>() + "\"";

    for (const std::string& header : std::vector<std::string>{tag, "W/" + tag, "\"other\", " + tag, "*", tag + " ,\"x\""}) {
        INFO(header);
        const auto reply = client.Get(logo_path, httplib::Headers{{"If-None-Match", header}});
        REQUIRE(reply);
        CHECK(reply->status == 304);
        CHECK(reply->body.empty());
        CHECK(reply->get_header_value("ETag") == tag);
    }
    for (const std::string& header : {std::string("\"stale\""), std::string("\"\""), std::string(""), tag.substr(0, tag.size() - 2) + "\""}) {
        INFO(header);
        const auto reply = client.Get(logo_path, httplib::Headers{{"If-None-Match", header}});
        REQUIRE(reply);
        CHECK(reply->status == 200);
    }
}

TEST_CASE("The line-up and the channel name the logo of a service, and null once it is removed", "[delivery][logo]")
{
    auto& served = fresh();
    auto client = served.client();
    const auto stored = nlohmann::json::parse(client.Put(logo_path, Served::authorized(), jpeg(), "image/jpeg")->body);

    const auto listed = nlohmann::json::parse(client.Get("/api/v1/lineup")->body);
    CHECK(listed.at(0).at("logo") == nlohmann::json{{"version", stored.at("version")}, {"contentType", "image/jpeg"}});
    CHECK(listed.at(1).at("logo").is_null());
    CHECK(nlohmann::json::parse(client.Get("/api/v1/channels/1")->body).at("logo") == listed.at(0).at("logo"));

    const auto removed = client.Delete(logo_path, Served::authorized());
    REQUIRE(removed);
    CHECK(removed->status == 204);
    CHECK(nlohmann::json::parse(client.Get("/api/v1/lineup")->body).at(0).at("logo").is_null());
    CHECK(client.Get(logo_path)->status == 404);
}

TEST_CASE("A request that changes a logo needs the token, and a host with none refuses it", "[delivery][logo]")
{
    auto& served = fresh();
    auto client = served.client();

    CHECK(client.Put(logo_path, png(), "image/png")->status == 401);
    CHECK(client.Put(logo_path, {{"Authorization", "Bearer wrong-wrong-wrong-wrong"}}, png(), "image/png")->status == 401);
    CHECK(client.Delete(logo_path)->status == 401);
    CHECK(client.Get(logo_path)->status == 404);

    Served open("");
    auto bare = open.client();
    const auto refused = bare.Put(logo_path, png(), "image/png");
    REQUIRE(refused);
    CHECK(refused->status == 403);
    CHECK(refused->body == R"({"code":"logo.disabled"})");
    CHECK(bare.Delete(logo_path)->status == 403);
    CHECK_FALSE(open.logos.info({8572, 203, ServiceId(1551)}).has_value());
}

TEST_CASE("A path that names no channel is refused before any logo is looked for", "[delivery][logo]")
{
    auto& served = fresh();
    auto client = served.client();

    for (const char* path : {"/api/v1/channels/one/logo", "/api/v1/channels/0/logo", "/api/v1/channels/99999999999/logo", "/api/v1/channels/-1/logo"}) {
        INFO(path);
        const auto reply = client.Get(path);
        REQUIRE(reply);
        CHECK(reply->status == 400);
        CHECK(reply->body == R"({"code":"channel.invalid"})");
    }
    const auto unknown = client.Get("/api/v1/channels/999/logo");
    CHECK(unknown->status == 404);
    CHECK(unknown->body == R"({"code":"channel.unknown"})");
    CHECK(client.Put("/api/v1/channels/999/logo", Served::authorized(), png(), "image/png")->status == 404);
    CHECK(client.Delete("/api/v1/channels/999/logo", Served::authorized())->status == 404);
    const auto absent = client.Get("/api/v1/channels/2/logo");
    CHECK(absent->status == 404);
    CHECK(absent->body == R"({"code":"logo.absent"})");
    CHECK(client.Delete("/api/v1/channels/2/logo", Served::authorized())->body == R"({"code":"logo.absent"})");
    CHECK(client.Get("/api/v1/channels/1/logo/extra")->status == 404);
}

TEST_CASE("An image the archive cannot keep is refused with its own status and changes nothing", "[delivery][logo]")
{
    auto& served = fresh();
    auto client = served.client();
    const auto kept = nlohmann::json::parse(client.Put(logo_path, Served::authorized(), png(60), "image/png")->body);

    const auto svg = client.Put(logo_path, Served::authorized(), "<svg xmlns=\"http://www.w3.org/2000/svg\"/>", "image/png");
    REQUIRE(svg);
    CHECK(svg->status == 415);
    CHECK(svg->body == R"({"code":"logo.unsupported"})");
    CHECK(client.Put(logo_path, Served::authorized(), "GIF89a....", "image/gif")->status == 415);
    CHECK(client.Put(logo_path, Served::authorized(), "\x89PNG", "image/png")->status == 415);
    const auto empty = client.Put(logo_path, Served::authorized(), "", "image/png");
    REQUIRE(empty);
    CHECK(empty->status == 413);
    CHECK(empty->body == R"({"code":"logo.too_large"})");

    const auto after = client.Get(logo_path);
    CHECK(after->get_header_value("ETag") == "\"" + kept.at("version").get<std::string>() + "\"");
}

TEST_CASE("An image of the largest size is kept, past the ordinary body limit, and one byte more is refused", "[delivery][logo]")
{
    auto& served = fresh();
    auto client = served.client();

    const auto largest = client.Put(logo_path, Served::authorized(), png(application::LogoKinds::most_bytes), "image/png");
    REQUIRE(largest);
    CHECK(largest->status == 200);
    CHECK(client.Get(logo_path)->body.size() == application::LogoKinds::most_bytes);
    CHECK(client.Put(logo_path, Served::authorized(), png(100 * 1024), "image/png")->status == 200);

    // Declared and never sent, so the refusal is read whole.
    const auto head = "PUT /api/v1/channels/1/logo HTTP/1.1\r\nAuthorization: Bearer " + std::string(secret) +
        "\r\nContent-Length: " + std::to_string(application::LogoKinds::most_bytes + 1);
    const auto over = raw_exchange(served.port, head, "");
    CHECK(over.find("HTTP/1.1 413") != std::string::npos);
    CHECK(over.find(R"({"code":"logo.too_large"})") != std::string::npos);
    CHECK(client.Get(logo_path)->body.size() == 100 * 1024);
}

TEST_CASE("A body over the ordinary limit is still refused on a route that takes no image", "[delivery][logo]")
{
    auto& served = fresh();
    auto client = served.client();

    const auto head = "POST /api/v1/scan HTTP/1.1\r\nAuthorization: Bearer " + std::string(secret) + "\r\nContent-Length: " + std::to_string(100 * 1024);
    const auto scan = raw_exchange(served.port, head, "");
    CHECK(scan.find("HTTP/1.1 413") != std::string::npos);
    CHECK(scan.find(R"({"code":"request.too_large"})") != std::string::npos);
    CHECK(client.Get("/api/v1/health")->status == 200);
}

TEST_CASE("A full archive refuses the logo of another service with 409 and still replaces one it holds", "[delivery][logo]")
{
    auto& served = fresh();
    auto client = served.client();
    const auto nth = [](std::size_t at) { return domain::ServiceIdentity{static_cast<std::uint16_t>(at / 1024), static_cast<std::uint16_t>(at % 1024), ServiceId(1)}; };
    const auto image = png();
    const auto bytes = std::as_bytes(std::span(image));
    for (std::size_t at = 0; at < application::LogoCatalogue::most_logos - 1; ++at) { REQUIRE(served.logos.set(nth(at), bytes).has_value()); }
    REQUIRE(client.Put(logo_path, Served::authorized(), png(), "image/png")->status == 200);

    const auto full = client.Put("/api/v1/channels/2/logo", Served::authorized(), png(), "image/png");
    CHECK(full->status == 409);
    CHECK(full->body == R"({"code":"logo.store_full"})");
    CHECK(client.Put(logo_path, Served::authorized(), jpeg(), "image/jpeg")->status == 200);
    CHECK(client.Delete(logo_path, Served::authorized())->status == 204);
    CHECK(client.Put("/api/v1/channels/2/logo", Served::authorized(), png(), "image/png")->status == 200);
}

TEST_CASE("A logo stays in the archive when its service leaves the line-up", "[delivery][logo]")
{
    auto& served = fresh();
    auto client = served.client();
    REQUIRE(client.Put(logo_path, Served::authorized(), png(), "image/png")->status == 200);
    {
        const std::scoped_lock lock(served.lineup.mutex);
        served.lineup.listed.clear();
    }

    CHECK(client.Get(logo_path)->status == 404);
    CHECK(served.logos.info({8572, 203, ServiceId(1551)}).has_value());
    {
        const std::scoped_lock lock(served.lineup.mutex);
        served.lineup.listed = {NumberedService{ScannedService{8572, 203, ServiceId(1551), std::nullopt, "Rai 1"}, 7}};
    }
    CHECK(client.Get("/api/v1/channels/7/logo")->status == 200);
}

TEST_CASE("A read made while the logo is replaced gets one image or the other, never a mixture", "[delivery][logo][concurrency]")
{
    auto& served = fresh();
    const auto first = png(5000);
    const auto second = jpeg(7000);
    REQUIRE(served.client().Put(logo_path, Served::authorized(), first, "image/png")->status == 200);
    std::atomic<bool> stop{false};
    std::atomic<int> torn{0};
    std::array<std::atomic<int>, 3> answered{};

    std::vector<std::jthread> threads;
    for (std::size_t reader = 0; reader < answered.size(); ++reader) {
        threads.emplace_back([&, reader] {
            auto client = served.client();
            const auto limit = std::chrono::steady_clock::now() + 30s;
            // Each reader goes on until it has had one image.
            while ((!stop || answered[reader] == 0) && std::chrono::steady_clock::now() < limit) {
                const auto reply = client.Get(logo_path);
                if (!reply || reply->status != 200) { continue; }
                ++answered[reader];
                if (reply->body != first && reply->body != second) { ++torn; }
            }
        });
    }
    threads.emplace_back([&] {
        auto client = served.client();
        for (int round = 0; round < 60; ++round) { (void)client.Put(logo_path, Served::authorized(), round % 2 == 0 ? second : first, "application/octet-stream"); }
        stop = true;
    });
    threads.clear();

    CHECK(torn == 0);
    for (const auto& count : answered) { CHECK(count > 0); }
}

TEST_CASE("The routes are the ones the contract names and the upload check reads only a put of a logo path", "[delivery][logo][isolated]")
{
    auto& served = fresh();
    const auto request_for = [](const char* method, const char* path) {
        httplib::Request request;
        request.method = method;
        request.path = path;
        return request;
    };
    const delivery::LogoRoutes routes(served.lineup, served.logos, std::make_shared<application::SilentDiagnostics>());
    CHECK(routes.body_limit(request_for("PUT", "/api/v1/channels/1/logo")) == application::LogoKinds::most_bytes);
    CHECK_FALSE(routes.body_limit(request_for("GET", "/api/v1/channels/1/logo")));
    CHECK_FALSE(routes.body_limit(request_for("PUT", "/api/v1/channels//logo")));
    CHECK_FALSE(routes.body_limit(request_for("PUT", "/api/v1/channels/1/2/logo")));
    CHECK_FALSE(routes.body_limit(request_for("PUT", "/api/v1/channels/1/logo/")));
    CHECK_FALSE(routes.body_limit(request_for("PUT", "/api/v1/channels/logo")));
    const qvn::testing::PreconditionTrap trap;
    CHECK_THROWS_AS(delivery::LogoRoutes(served.lineup, served.logos, nullptr), qvn::testing::PreconditionViolation);
}

TEST_CASE("A body with no declared length is refused with 411 on every route, the logo included", "[delivery][logo][framing]")
{
    // Its own server, so no other case shares its workers.
    Served served;
    // Headers decide; a body left unread would reset.
    const std::string no_body;
    const std::string auth = std::string("Authorization: Bearer ") + secret + "\r\n";

    for (const std::string& head : {"PUT /api/v1/channels/1/logo HTTP/1.1\r\n" + auth + "Transfer-Encoding: chunked",
             "POST /api/v1/scan HTTP/1.1\r\n" + auth + "Transfer-Encoding: chunked"}) {
        INFO(head);
        const auto answer = raw_exchange(served.port, head, no_body);
        CHECK(answer.find("HTTP/1.1 411") != std::string::npos);
        CHECK(answer.find(R"({"code":"request.length_required"})") != std::string::npos);
    }
    CHECK_FALSE(served.logos.info({8572, 203, ServiceId(1551)}).has_value());
}

TEST_CASE("A coding and a length together are refused by the library with 400, before any route is reached", "[delivery][logo][framing]")
{
    Served served;
    const std::string head = "PUT /api/v1/channels/1/logo HTTP/1.1\r\nAuthorization: Bearer " + std::string(secret) + "\r\nTransfer-Encoding: chunked\r\nContent-Length: 5";

    const auto answer = raw_exchange(served.port, head, "");

    // The library refuses it first; ours would say 411.
    CHECK(answer.find("HTTP/1.1 400") != std::string::npos);
    CHECK_FALSE(served.logos.info({8572, 203, ServiceId(1551)}).has_value());
}

TEST_CASE("A fixture that is reset after a write finds no logo left for the next write", "[delivery][logo][fixture]")
{
    write_to_a_clean_archive(fresh());
    write_to_a_clean_archive(fresh());
}

TEST_CASE("A declared length shorter than the body is the length that counts, and the rest is no image", "[delivery][logo][framing]")
{
    Served served;
    const auto image = png(40);
    const std::string head = "PUT /api/v1/channels/1/logo HTTP/1.1\r\nAuthorization: Bearer " + std::string(secret) + "\r\nContent-Length: 10";

    const auto answer = raw_exchange(served.port, head, image);

    CHECK(answer.find("HTTP/1.1 200") != std::string::npos);
    CHECK(served.logos.info({8572, 203, ServiceId(1551)})->size == 10);
}

TEST_CASE("A declared length longer than the body keeps the logo as it was", "[delivery][logo][framing]")
{
    // A short read bound ends an unfinished body.
    Served served(secret, 150ms);
    const std::string head = "PUT /api/v1/channels/1/logo HTTP/1.1\r\nAuthorization: Bearer " + std::string(secret) + "\r\nContent-Length: 300";
    const std::string body(reinterpret_cast<const char*>(png(40).data()), 40);
    qvn::testing::LoopbackHttpPeer peer(served.port);
    REQUIRE(peer.connected());
    REQUIRE(peer.send(head + "\r\nHost: localhost\r\n\r\n" + body));

    // The end event is the server closing the connection.
    const auto answer = peer.read(10s);

    CHECK(peer.closed());
    CHECK(answer.find("HTTP/1.1 200") == std::string::npos);
    CHECK_FALSE(served.logos.info({8572, 203, ServiceId(1551)}).has_value());
}

TEST_CASE("A declared length over the limit is refused from the headers, with the body never sent", "[delivery][logo][framing]")
{
    auto& served = fresh();
    const std::string auth = "Authorization: Bearer " + std::string(secret);

    const auto image = raw_exchange(served.port, "PUT /api/v1/channels/1/logo HTTP/1.1\r\n" + auth + "\r\nContent-Length: 262145", "");
    CHECK(image.find("HTTP/1.1 413") != std::string::npos);
    CHECK(image.find(R"({"code":"logo.too_large"})") != std::string::npos);
    const auto scan = raw_exchange(served.port, "POST /api/v1/scan HTTP/1.1\r\n" + auth + "\r\nContent-Length: 65537", "");
    CHECK(scan.find("HTTP/1.1 413") != std::string::npos);
    CHECK(scan.find(R"({"code":"request.too_large"})") != std::string::npos);
    const auto number = raw_exchange(served.port, "PUT /api/v1/channels/1/logo HTTP/1.1\r\n" + auth + "\r\nContent-Length: 99999999999999999999999", "");
    // A length that fits no number is refused, never read.
    CHECK(number.find("HTTP/1.1 4") != std::string::npos);
    const auto garbled = raw_exchange(served.port, "PUT /api/v1/channels/1/logo HTTP/1.1\r\n" + auth + "\r\nContent-Length: ten", "");
    CHECK(garbled.find("HTTP/1.1 2") == std::string::npos);
    CHECK_FALSE(served.logos.info({8572, 203, ServiceId(1551)}).has_value());
}

TEST_CASE("The limits and the formats of the shared logo cases are those of the library and of its routes", "[delivery][logo][contract]")
{
    const auto cases = logo_cases();
    CHECK(cases.at("mostBytes").get<std::size_t>() == application::LogoKinds::most_bytes);
    CHECK(cases.at("mostLogos").get<std::size_t>() == application::LogoCatalogue::most_logos);

    for (const auto& format : cases.at("formats")) {
        INFO(format.at("name").get<std::string>());
        auto& served = fresh();
        auto client = served.client();
        auto image = bytes_of(format.at("signature").get<std::string>());
        image.resize(64, 'z');

        const auto put = client.Put(logo_path, Served::authorized(), image, "application/octet-stream");
        REQUIRE(put);
        CHECK(put->status == 200);
        const auto stored = nlohmann::json::parse(put->body);
        CHECK(stored.at("contentType") == format.at("contentType"));
        const auto get = client.Get(logo_path);
        REQUIRE(get);
        CHECK(get->get_header_value("Content-Type") == format.at("contentType").get<std::string>());
        CHECK(get->body == image);
    }
}

TEST_CASE("Every refusal of the shared logo cases is answered with its status and its code and changes nothing", "[delivery][logo][contract]")
{
    const auto cases = logo_cases();
    for (const auto& refused : cases.at("refused")) {
        INFO(refused.at("name").get<std::string>());
        auto& served = fresh();
        auto client = served.client();
        const auto status = refused.at("status").get<int>();
        const auto body = "{\"code\":\"" + refused.at("code").get<std::string>() + "\"}";
        REQUIRE(client.Put("/api/v1/channels/2/logo", Served::authorized(), png(60), "image/png")->status == 200);

        if (refused.contains("contentLength")) {
            const auto head = "PUT /api/v1/channels/1/logo HTTP/1.1\r\nAuthorization: Bearer " + std::string(secret) +
                "\r\nContent-Length: " + std::to_string(refused.at("contentLength").get<std::size_t>());
            const auto answer = raw_exchange(served.port, head, "");
            CHECK(answer.find("HTTP/1.1 " + std::to_string(status)) != std::string::npos);
            CHECK(answer.find(body) != std::string::npos);
        } else {
            if (refused.contains("storeSize")) { fill_archive(served, refused.at("storeSize").get<std::size_t>() - 1); }
            if (refused.contains("pngWithSize")) {
                // Declared and never sent, so the refusal is read whole.
                const auto head = "PUT /api/v1/channels/1/logo HTTP/1.1\r\nAuthorization: Bearer " + std::string(secret) +
                    "\r\nContent-Length: " + std::to_string(refused.at("pngWithSize").get<std::size_t>());
                const auto answer = raw_exchange(served.port, head, "");
                CHECK(answer.find("HTTP/1.1 " + std::to_string(status)) != std::string::npos);
                CHECK(answer.find(body) != std::string::npos);
            } else {
                // A full archive refuses a good image.
                const auto sent = refused.contains("storeSize") ? png() : bytes_of(refused.value("bytes", std::string()));
                const auto reply = client.Put(logo_path, Served::authorized(), sent, "image/png");
                REQUIRE(reply);
                CHECK(reply->status == status);
                CHECK(reply->body == body);
            }
        }
        CHECK_FALSE(served.logos.info({8572, 203, ServiceId(1551)}).has_value());
        CHECK(served.logos.info({8572, 203, ServiceId(1552)})->size == 60);
    }
}

TEST_CASE("The channel document, the answer of a put and the headers are those of the shared logo cases", "[delivery][logo][contract]")
{
    const auto cases = logo_cases();
    auto& served = fresh();
    auto client = served.client();
    const auto put = client.Put(logo_path, Served::authorized(), png(67), "image/png");
    REQUIRE(put);
    const auto version = nlohmann::json::parse(put->body).at("version").get<std::string>();

    CHECK(put->body == with_version(cases.at("put").at("body").get<std::string>(), version));

    const auto lineup = client.Get("/api/v1/lineup");
    REQUIRE(lineup);
    // Dumps keep the member order, which is compared.
    const auto& document = cases.at("channelDocument");
    const auto listed = nlohmann::ordered_json::parse(lineup->body);
    const auto expected = [&](const std::string& member) { return nlohmann::ordered_json::parse("{" + member + "}").at("logo").dump(); };
    REQUIRE(listed.size() == 2);
    CHECK(listed.at(0).at("logo").dump() == expected(with_version(document.at("with").get<std::string>(), version)));
    CHECK(listed.at(1).at("logo").dump() == expected(document.at("without").get<std::string>()));

    const auto& headers = cases.at("headers");
    const auto get = client.Get(logo_path);
    REQUIRE(get);
    CHECK(get->get_header_value("Content-Type") == headers.at("contentType").get<std::string>());
    CHECK(get->get_header_value("ETag") == "\"" + version + "\"");
    // The example tag is a quoted version.
    const auto example = headers.at("etag").get<std::string>();
    CHECK(example.size() == version.size() + 2);
    CHECK((example.front() == '"' && example.back() == '"'));
    CHECK(get->get_header_value("Cache-Control") == headers.at("cacheControl").get<std::string>());
    const auto nosniff = headers.at("nosniff").get<std::string>();
    CHECK(get->get_header_value("X-Content-Type-Options") == nosniff.substr(nosniff.find(": ") + 2));
    const auto unchanged = client.Get(logo_path, httplib::Headers{{"If-None-Match", "\"" + version + "\""}});
    REQUIRE(unchanged);
    CHECK(unchanged->status == headers.at("ifNoneMatch").get<int>());
}

TEST_CASE("Every refusal of the routes in the shared logo cases is answered with its status and its code", "[delivery][logo][contract]")
{
    const auto cases = logo_cases();
    for (const auto& refused : cases.at("routes").at("refused")) {
        INFO(refused.at("name").get<std::string>());
        const bool without_token = refused.value("host", std::string()) == "without-token";
        Served open("");
        auto& served = without_token ? open : fresh();
        const auto method = refused.at("method").get<std::string>();
        const auto path = refused.value("path", std::string(logo_path));
        const auto status = refused.at("status").get<int>();
        const auto body = "{\"code\":\"" + refused.at("code").get<std::string>() + "\"}";
        const auto token = refused.value("token", std::string("valid"));
        const auto authorization = token == "wrong" ? httplib::Headers{{"Authorization", "Bearer wrong-wrong-wrong-wrong"}}
            : method == "GET" ? httplib::Headers{} : Served::authorized();

        if (refused.value("chunked", false)) {
            const auto head = method + " " + path + " HTTP/1.1\r\nAuthorization: Bearer " + secret + "\r\nTransfer-Encoding: chunked";
            const auto answer = raw_exchange(served.port, head, "");
            CHECK(answer.find("HTTP/1.1 " + std::to_string(status)) != std::string::npos);
            CHECK(answer.find(body) != std::string::npos);
            continue;
        }
        auto client = served.client();
        const auto reply = method == "GET" ? client.Get(path, authorization) : client.Put(path, authorization, png(), "image/png");
        REQUIRE(reply);
        CHECK(reply->status == status);
        CHECK(reply->body == body);
    }
}

TEST_CASE("A logo whose image vanished from the storage is absent at its address, leaves the line-up with the first question and takes a new image after", "[delivery][logo][storage]")
{
    auto& served = fresh();
    auto client = served.client();
    REQUIRE(client.Put(logo_path, Served::authorized(), png(80), "image/png")->status == 200);
    REQUIRE(nlohmann::json::parse(client.Get("/api/v1/lineup")->body)[0]["logo"].is_object());

    served.logos.lose_images();
    const auto gone = client.Get(logo_path);

    REQUIRE(gone);
    CHECK(gone->status == 404);
    CHECK(gone->body == R"({"code":"logo.absent"})");
    // The first question dropped it from the line-up.
    CHECK(nlohmann::json::parse(client.Get("/api/v1/lineup")->body)[0]["logo"].is_null());
    CHECK(client.Delete(logo_path, Served::authorized())->status == 404);
    CHECK(client.Get(logo_path, httplib::Headers{{"If-None-Match", "\"anything\""}})->status == 404);

    const auto again = client.Put(logo_path, Served::authorized(), jpeg(60), "image/jpeg");
    REQUIRE(again);
    CHECK(again->status == 200);
    const auto read = client.Get(logo_path);
    REQUIRE(read);
    CHECK(read->status == 200);
    CHECK(read->get_header_value("Content-Type") == "image/jpeg");
    CHECK(read->body == jpeg(60));
}