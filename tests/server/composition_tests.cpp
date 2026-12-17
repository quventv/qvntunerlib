#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <fstream>
#include <memory>
#include <optional>
#include <regex>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <httplib.h>

#include "device_passport_fixtures.hpp"
#include "fake_backend.hpp"
#include "qvntuner/server.hpp"

using namespace qvn;

namespace {

/// @brief Answers a passport for every device, as a platform that reads them does.
class AnyPassport final : public application::DeviceCapabilityProbe {
public:
    /// @inheritdoc
    [[nodiscard]] std::expected<application::DevicePassport, application::TunerError> probe(const application::TunerDevice&, std::size_t) const override
    {
        return testing::bare_passport();
    }
};

/// @brief Makes a channel on a terrestrial carrier.
/// @param number The assigned number.
/// @return The channel.
application::Channel channel(std::uint32_t number)
{
    return application::Channel{application::NumberedService{application::ScannedService{1, 1, domain::ServiceId(1), std::nullopt, "n"}, number},
        std::make_shared<domain::TerrestrialMultiplex>(*domain::Frequency::from_hertz(474'000'000), 8'000'000, std::nullopt)};
}

/// @brief Reads the routes the native interface document puts in its table, with the placeholders filled.
/// @return The method and the path of each route, once.
std::vector<std::pair<std::string, std::string>> documented_routes()
{
    const std::ifstream file(QVN_NATIVE_API_DOC);
    std::stringstream text;
    text << file.rdbuf();
    std::vector<std::pair<std::string, std::string>> routes;
    std::set<std::string> seen;
    const std::regex row(R"(^\| `(GET|POST|PUT|DELETE) (/[^` ]*)`)");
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
        path = std::regex_replace(path, std::regex("<onid>.<tsid>.<sid>"), "1.1.1");
        path = std::regex_replace(path, std::regex("from=<unix>"), "from=1800000000");
        path = std::regex_replace(path, std::regex("to=<unix>"), "to=1800003600");
        if (seen.insert(parts[1].str() + path).second) { routes.emplace_back(parts[1], "/api/v1" + path); }
    }
    return routes;
}

} // namespace

TEST_CASE("Every route the native interface document describes is mounted by a server over a session", "[server][composition]")
{
    const auto state = std::make_shared<testing::FakeBackendState>();
    state->devices = {application::TunerDevice{"/dev/dvb/adapter0/frontend0", "", {"DVB-T"}, std::nullopt, std::nullopt}};
    auto dependencies = testing::dependencies_for(state, {channel(1)});
    dependencies.probe = std::make_unique<AnyPassport>();
    auto session = testing::session_from(std::move(dependencies));
    qvntuner::ServerOptions options;
    options.port = 0;
    options.api_port = 0;
    const auto server = qvntuner::Server::start(session, options);
    REQUIRE(server);
    const auto routes = documented_routes();
    // Each method and path of the document, once.
    REQUIRE(routes.size() == 32);

    for (const auto& [method, path] : routes) {
        INFO(method << ' ' << path);
        httplib::Client client("127.0.0.1", server->api_port());
        const auto answer = method == "GET" ? client.Get(path) : method == "POST" ? client.Post(path, "", "application/json")
            : method == "PUT" ? client.Put(path, "", "application/octet-stream") : client.Delete(path);
        REQUIRE(answer);
        // A mounted route that finds nothing names why.
        CHECK((answer->status != 404 || answer->body.starts_with(R"({"code":")")));
    }
    httplib::Client unmounted("127.0.0.1", server->api_port());
    const auto missing = unmounted.Get("/api/v1/not-a-route");
    REQUIRE(missing);
    CHECK(missing->status == 404);
    CHECK(missing->body.empty());
}

TEST_CASE("The routes of the line-up, the guide, the devices and the teletext are the ones the document names", "[server][composition]")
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

TEST_CASE("The refresh of the guide the native interface starts is the refresh of the session", "[server][composition]")
{
    const auto state = std::make_shared<testing::FakeBackendState>();
    auto session = testing::session_from(testing::dependencies_for(state, {channel(1)}));
    qvntuner::ServerOptions options;
    options.port = 0;
    options.api_port = 0;
    options.token = "0123456789abcdef";
    const auto server = qvntuner::Server::start(session, options);
    REQUIRE(server);
    httplib::Client client("127.0.0.1", server->api_port());
    const httplib::Headers bearer{{"Authorization", "Bearer 0123456789abcdef"}};

    const auto started = client.Post("/api/v1/guide/refresh", bearer, "", "application/json");

    REQUIRE(started);
    CHECK(started->status < 500);
    CHECK(session.guide_refresh_status().running);
    session.stop_guide_refresh();
}