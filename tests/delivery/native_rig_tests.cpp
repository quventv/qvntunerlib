#include <algorithm>
#include <cstdint>
#include <fstream>
#include <regex>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "../fuzz/native_rig.hpp"

namespace {

using qvn::delivery::testing::NativeRig;

/// @brief A method and a path.
struct Route {
    /// @brief The method.
    std::string method;
    /// @brief The path.
    std::string path;
};

/// @brief Reads the routes the interface document lists, with a concrete value for each placeholder.
/// @return The method and the path of each row of the table of routes.
std::vector<Route> documented_routes()
{
    std::ifstream file(QVN_DOCS_DIR "/native-api.md");
    const std::regex row(R"(^\| `(GET|POST|PUT|DELETE) (/[^`?]*)[^`]*`)");
    const std::vector<std::pair<std::string, std::string>> values{
        {"[/<subcode>]", ""}, {"<number>", "1"}, {"<n>", "1"}, {"<id>", "0123456789abcdef0123456789abcdef"}, {"<page>", "100"}};
    std::vector<Route> routes;
    for (std::string line; std::getline(file, line);) {
        std::smatch found;
        if (!std::regex_search(line, found, row)) { continue; }
        std::string path = found[2];
        for (const auto& [placeholder, value] : values) {
            for (auto at = path.find(placeholder); at != std::string::npos; at = path.find(placeholder, at + value.size())) { path.replace(at, placeholder.size(), value); }
        }
        routes.push_back({found[1], "/api/v1" + path});
    }
    return routes;
}

/// @brief Asks the rig for a route and keeps what it answered after the headers, with the status line.
/// @param rig The rig.
/// @param route The route.
/// @return The status line and the body.
std::string answer_to(NativeRig& rig, const Route& route)
{
    const std::string request = route.method + " " + route.path + " HTTP/1.1\r\nHost: localhost\r\nAuthorization: Bearer " + std::string(qvn::delivery::testing::token) +
        "\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
    const auto answer = rig.probe.exercise({reinterpret_cast<const std::uint8_t*>(request.data()), request.size()});
    const auto line = answer.substr(0, answer.find("\r\n"));
    const auto split = answer.find("\r\n\r\n");
    return line + "|" + (split == std::string::npos ? std::string() : answer.substr(split + 4));
}

} // namespace

TEST_CASE("Every route the interface document lists is mounted by the groups the rig of the fuzz builds", "[delivery][fuzz][contract]")
{
    NativeRig rig;
    const auto unmounted = answer_to(rig, {"GET", "/api/v1/no/such/route"});
    const auto routes = documented_routes();
    REQUIRE(routes.size() >= 30);

    std::size_t checked = 0;
    for (const auto& route : routes) {
        // The server mounts the events, not the rig.
        if (route.path == "/api/v1/events") { continue; }
        INFO(route.method << " " << route.path);
        CHECK(answer_to(rig, route) != unmounted);
        ++checked;
    }
    CHECK(checked >= 30);
}

TEST_CASE("The rig tells a route that is not mounted from one that is, by what it answers", "[delivery][fuzz]")
{
    NativeRig rig;

    CHECK(answer_to(rig, {"GET", "/api/v1/no/such/route"}) == answer_to(rig, {"GET", "/api/v1/also/none"}));
    CHECK(answer_to(rig, {"GET", "/api/v1/scan/plans"}) != answer_to(rig, {"GET", "/api/v1/no/such/route"}));
}