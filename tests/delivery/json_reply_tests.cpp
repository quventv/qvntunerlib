#include <string>

#include <catch2/catch_test_macros.hpp>

#include "delivery/json_reply.hpp"

using qvn::delivery::JsonReply;

TEST_CASE("A document is set with the JSON content type and leaves the status alone", "[delivery][reply]")
{
    httplib::Response response;
    response.status = 202;

    JsonReply(response).document(R"({"a":1})");

    CHECK(response.status == 202);
    CHECK(response.body == R"({"a":1})");
    CHECK(response.get_header_value("Content-Type") == "application/json");
}

TEST_CASE("A refusal sets the status and the document of its code", "[delivery][reply]")
{
    httplib::Response response;

    JsonReply(response).refuse(404, "channel.unknown");

    CHECK(response.status == 404);
    CHECK(response.body == R"({"code":"channel.unknown"})");
    CHECK(response.get_header_value("Content-Type") == "application/json");
}

TEST_CASE("A code is written as a JSON string whatever it holds", "[delivery][reply]")
{
    httplib::Response response;

    JsonReply(response).refuse(400, std::string("a\"b\\c\n") + "\xFF" + "d");

    CHECK(response.body == "{\"code\":\"a\\\"b\\\\c\\u000a\xEF\xBF\xBD" "d\"}");
}

TEST_CASE("A later refusal replaces the document and the status of an earlier one", "[delivery][reply]")
{
    httplib::Response response;
    const JsonReply reply(response);

    reply.refuse(503, "first");
    reply.refuse(409, "second");

    CHECK(response.status == 409);
    CHECK(response.body == R"({"code":"second"})");
}

TEST_CASE("A response is marked as one no cache may keep", "[delivery][reply]")
{
    httplib::Response response;

    JsonReply(response).uncached();

    CHECK(response.get_header_value("Cache-Control") == "no-store");
    CHECK(response.body.empty());
}
