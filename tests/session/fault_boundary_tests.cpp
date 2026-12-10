#include <expected>
#include <stdexcept>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "recording_diagnostics.hpp"
#include "session/fault_boundary.hpp"

using qvn::session::FaultBoundary;
using qvn::application::DiagnosticLevel;
using qvn::testing::RecordingDiagnostics;
using qvntuner::Error;

TEST_CASE("An operation that answers is answered as it was, with nothing logged", "[session][boundary]")
{
    RecordingDiagnostics log;
    const FaultBoundary boundary(log);

    const auto refused = boundary.refusing("step", Error::tuner_failed, []() -> std::expected<int, Error> { return std::unexpected(Error::tuner_busy); });
    const auto kept = boundary.refusing("step", Error::tuner_failed, []() -> std::expected<int, Error> { return 5; });

    REQUIRE_FALSE(refused);
    CHECK(refused.error() == Error::tuner_busy);
    CHECK(kept.value() == 5);
    CHECK(log.lines().empty());
}

TEST_CASE("An operation that throws is refused with the error of the caller and its cause is logged once", "[session][boundary]")
{
    RecordingDiagnostics log;
    const FaultBoundary boundary(log);

    const auto result = boundary.refusing("opening", Error::tuner_failed, []() -> std::expected<void, Error> { throw std::runtime_error("cause of it"); });

    REQUIRE_FALSE(result);
    CHECK(result.error() == Error::tuner_failed);
    REQUIRE(log.lines().size() == 1);
    CHECK(log.lines().front().level == DiagnosticLevel::error);
    CHECK(log.lines().front().message.find("opening") != std::string::npos);
    CHECK(log.lines().front().message.find("cause of it") != std::string::npos);
}

TEST_CASE("An operation that throws something that is not an exception is refused too", "[session][boundary]")
{
    RecordingDiagnostics log;
    const FaultBoundary boundary(log);

    const auto result = boundary.refusing("opening", Error::tuner_failed, []() -> std::expected<void, Error> { throw 7; });

    REQUIRE_FALSE(result);
    CHECK(result.error() == Error::tuner_failed);
}

TEST_CASE("A fallback is the answer of an operation that threw, and only then", "[session][boundary]")
{
    RecordingDiagnostics log;
    const FaultBoundary boundary(log);

    const auto answered = boundary.falling_back("read", std::vector<int>{}, [] { return std::vector<int>{1, 2}; });
    const auto fell_back = boundary.falling_back("read", std::vector<int>{9}, []() -> std::vector<int> { throw std::runtime_error("gone"); });

    CHECK(answered == std::vector<int>{1, 2});
    CHECK(fell_back == std::vector<int>{9});
    REQUIRE(log.lines().size() == 1);
    CHECK(log.lines().front().message.find("gone") != std::string::npos);
}

TEST_CASE("An attempt says in its type that the operation threw", "[session][boundary]")
{
    RecordingDiagnostics log;
    const FaultBoundary boundary(log);

    const auto value = boundary.attempting("read", [] { return 3; });
    const auto nothing = boundary.attempting("read", [] {});
    const auto faulted = boundary.attempting("read", []() -> int { throw std::runtime_error("broken"); });
    const auto faulted_void = boundary.attempting("read", [] { throw std::runtime_error("broken"); });

    CHECK(value.value() == 3);
    CHECK(nothing.has_value());
    REQUIRE_FALSE(faulted);
    REQUIRE_FALSE(faulted_void);
    REQUIRE(log.lines().size() == 2);
    CHECK(log.lines().back().message.find("broken") != std::string::npos);
}

TEST_CASE("A cause that cannot be read is still written as a line", "[session][boundary]")
{
    RecordingDiagnostics log;
    const FaultBoundary boundary(log);

    const auto result = boundary.refusing("opening", Error::tuner_failed, []() -> std::expected<void, Error> { throw 7; });

    REQUIRE_FALSE(result);
    REQUIRE(log.lines().size() == 1);
    CHECK(log.lines().front().site == "session.fault");
}
