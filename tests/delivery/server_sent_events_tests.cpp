#include <catch2/catch_test_macros.hpp>

#include "delivery/server_sent_events.hpp"
#include "precondition_trap.hpp"

using qvn::delivery::ServerSentEvents;

TEST_CASE("An event with data and no name is one data line and an empty line", "[delivery][sse]")
{
    CHECK(ServerSentEvents().data(R"({"a":1})") == "data: {\"a\":1}\n\n");
}

TEST_CASE("An event with a name puts the name before the data", "[delivery][sse]")
{
    CHECK(ServerSentEvents().event("signal", "42") == "event: signal\ndata: 42\n\n");
}

TEST_CASE("Data with several lines is written as one data field per line, whatever ends the lines", "[delivery][sse]")
{
    const ServerSentEvents writer;

    CHECK(writer.data("one\ntwo") == "data: one\ndata: two\n\n");
    CHECK(writer.data("one\r\ntwo") == "data: one\ndata: two\n\n");
    CHECK(writer.data("one\rtwo") == "data: one\ndata: two\n\n");
    CHECK(writer.event("e", "a\n\nb") == "event: e\ndata: a\ndata: \ndata: b\n\n");
}

TEST_CASE("Data that ends with a line ending keeps the empty last line, and empty data is one empty field", "[delivery][sse]")
{
    const ServerSentEvents writer;

    CHECK(writer.data("one\n") == "data: one\ndata: \n\n");
    CHECK(writer.data("") == "data: \n\n");
}

TEST_CASE("The keep-alive is a comment that a reader ignores", "[delivery][sse]")
{
    CHECK(ServerSentEvents().keep_alive() == ": keep-alive\n\n");
}

TEST_CASE("A name that is empty or has a line ending is a violation of the precondition", "[delivery][sse]")
{
    const qvn::testing::PreconditionTrap trap;
    const ServerSentEvents writer;

    CHECK_THROWS_AS(writer.event("", "x"), qvn::testing::PreconditionViolation);
    CHECK_THROWS_AS(writer.event("a\nb", "x"), qvn::testing::PreconditionViolation);
    CHECK_THROWS_AS(writer.event("a\rb", "x"), qvn::testing::PreconditionViolation);
}
