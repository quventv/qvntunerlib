#include <string>

#include <catch2/catch_test_macros.hpp>

#include "delivery/route_group.hpp"

using qvn::delivery::BearerToken;
using qvn::delivery::TokenGate;

namespace {

/// @brief Makes a request that carries a value in its authorization header.
/// @param value The value.
/// @return The request.
httplib::Request carrying(const std::string& value)
{
    httplib::Request request;
    request.headers.emplace("Authorization", value);
    return request;
}

} // namespace

TEST_CASE("A request that carries the secret is admitted and the response is untouched", "[delivery][token]")
{
    const BearerToken token("0123456789abcdef");
    const TokenGate gate(token);
    httplib::Response response;

    CHECK(gate.admits(carrying("Bearer 0123456789abcdef"), response, "thing.disabled"));

    CHECK(response.status == -1);
    CHECK(response.body.empty());
    CHECK_FALSE(response.has_header("Cache-Control"));
}

TEST_CASE("A request that does not carry the secret is refused as 401 and the refusal is not cached", "[delivery][token]")
{
    const BearerToken token("0123456789abcdef");
    const TokenGate gate(token);
    const std::string refused[] = {"Bearer 0123456789abcdeX", "Bearer 0123456789abcde", "Bearer 0123456789abcdef0", "bearer 0123456789abcdef",
        "Basic 0123456789abcdef", "0123456789abcdef", "Bearer ", ""};

    for (const auto& sent : refused) {
        INFO(sent);
        httplib::Response response;

        CHECK_FALSE(gate.admits(carrying(sent), response, "thing.disabled"));

        CHECK(response.status == 401);
        CHECK(response.body == R"({"code":"token.invalid"})");
        CHECK(response.get_header_value("Cache-Control") == "no-store");
    }
}

TEST_CASE("A request with no header or with two is refused as 401", "[delivery][token]")
{
    const BearerToken token("0123456789abcdef");
    const TokenGate gate(token);
    httplib::Response none;
    httplib::Request twice = carrying("Bearer 0123456789abcdef");
    twice.headers.emplace("Authorization", "Bearer 0123456789abcdef");
    httplib::Response doubled;

    CHECK_FALSE(gate.admits(httplib::Request(), none, "thing.disabled"));
    CHECK_FALSE(gate.admits(twice, doubled, "thing.disabled"));

    CHECK(none.status == 401);
    CHECK(doubled.status == 401);
}

TEST_CASE("A host with no secret refuses every request as 403 with the code the group names", "[delivery][token]")
{
    const BearerToken token("");
    const TokenGate gate(token);

    for (const auto& sent : {std::string("Bearer "), std::string("Bearer anything"), std::string()}) {
        httplib::Response response;

        CHECK_FALSE(gate.admits(carrying(sent), response, "scan.disabled"));

        CHECK(response.status == 403);
        CHECK(response.body == R"({"code":"scan.disabled"})");
        CHECK(response.get_header_value("Cache-Control") == "no-store");
    }
}
