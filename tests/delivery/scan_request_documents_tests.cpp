#include <optional>
#include <string>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "delivery/scan_request_documents.hpp"

using qvn::delivery::ScanRequestDocuments;
using qvn::delivery::ScanRequestError;

TEST_CASE("A body that is empty or blank, or an empty object, asks for the configured plan", "[delivery][api][scan]")
{
    const auto body = GENERATE(std::string(), std::string(" "), std::string("\r\n\t "), std::string("{}"), std::string(" { } "), std::string("{\n}\n"));

    const auto asked = ScanRequestDocuments().plan(body);

    REQUIRE(asked);
    CHECK_FALSE(asked->has_value());
}

TEST_CASE("A body that names a plan gives its name as written", "[delivery][api][scan]")
{
    const auto [body, name] = GENERATE(table<std::string, std::string>({
        {R"({"plan":"uk"})", "uk"},
        {R"( { "plan" : "france" } )", "france"},
        {R"({"plan":""})", ""},
        {R"({"plan":"é"})", "\xC3\xA9"},
        {R"({"plan":"a\"b"})", "a\"b"},
    }));

    const auto asked = ScanRequestDocuments().plan(body);

    REQUIRE(asked);
    REQUIRE(asked->has_value());
    CHECK(**asked == name);
}

TEST_CASE("A name as long as the body allows is passed on for the table to refuse", "[delivery][api][scan]")
{
    const std::string name(60000, 'x');

    const auto asked = ScanRequestDocuments().plan(R"({"plan":")" + name + R"("})");

    REQUIRE(asked);
    REQUIRE(asked->has_value());
    CHECK(**asked == name);
}

TEST_CASE("A body that is not an empty object or one plan is refused", "[delivery][api][scan]")
{
    const auto body = GENERATE(as<std::string>{},
        "null", "true", "3", R"("uk")", "[]", R"(["uk"])", R"({"plan":null})", R"({"plan":3})", R"({"plan":true})",
        R"({"plan":["uk"]})", R"({"plan":{"name":"uk"}})", R"({"Plan":"uk"})", R"({"channel":3})", R"({"plan":"uk","plan":"uk"})",
        R"({"plan":"a","plan":"b"})", R"({"plan":"uk","extra":1})", R"({"extra":{"plan":"uk"}})", R"({"plan":"uk"}})",
        R"({"plan":"uk"} x)", R"({"plan":"uk")", R"({"plan":"uk)", R"({"plan")", "{", "}", "plan=uk", R"({'plan':'uk'})",
        "{\"plan\":\"\xFF\"}");

    const auto asked = ScanRequestDocuments().plan(body);

    REQUIRE_FALSE(asked);
    CHECK(asked.error() == ScanRequestError::malformed);
    CHECK(code_of(asked.error()) == "scan.invalid");
}

TEST_CASE("A deeply nested body is refused without recursing through it", "[delivery][api][scan]")
{
    const std::string deep(30000, '[');

    const auto asked = ScanRequestDocuments().plan(deep);

    REQUIRE_FALSE(asked);
    CHECK(asked.error() == ScanRequestError::malformed);
}
