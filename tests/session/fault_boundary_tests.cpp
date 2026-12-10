#include <expected>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <spdlog/logger.h>
#include <spdlog/sinks/ostream_sink.h>

#include "session/fault_boundary.hpp"

using qvn::session::FaultBoundary;
using qvntuner::Error;

namespace {

/// @brief A logger that writes to a string the case can read.
struct CapturedLog {
    std::ostringstream text;
    std::shared_ptr<spdlog::logger> logger = std::make_shared<spdlog::logger>("boundary-test", std::make_shared<spdlog::sinks::ostream_sink_mt>(text));

    CapturedLog() { logger->set_level(spdlog::level::trace); logger->flush_on(spdlog::level::trace); }
};

} // namespace

TEST_CASE("An operation that answers is answered as it was, with nothing logged", "[session][boundary]")
{
    CapturedLog log;
    const FaultBoundary boundary(log.logger);

    const auto refused = boundary.refusing("step", Error::tuner_failed, []() -> std::expected<int, Error> { return std::unexpected(Error::tuner_busy); });
    const auto kept = boundary.refusing("step", Error::tuner_failed, []() -> std::expected<int, Error> { return 5; });

    REQUIRE_FALSE(refused);
    CHECK(refused.error() == Error::tuner_busy);
    CHECK(kept.value() == 5);
    CHECK(log.text.str().empty());
}

TEST_CASE("An operation that throws is refused with the error of the caller and its cause is logged once", "[session][boundary]")
{
    CapturedLog log;
    const FaultBoundary boundary(log.logger);

    const auto result = boundary.refusing("opening", Error::tuner_failed, []() -> std::expected<void, Error> { throw std::runtime_error("cause of it"); });

    REQUIRE_FALSE(result);
    CHECK(result.error() == Error::tuner_failed);
    const auto written = log.text.str();
    CHECK(written.find("opening") != std::string::npos);
    CHECK(written.find("cause of it") != std::string::npos);
}

TEST_CASE("An operation that throws something that is not an exception is refused too", "[session][boundary]")
{
    CapturedLog log;
    const FaultBoundary boundary(log.logger);

    const auto result = boundary.refusing("opening", Error::tuner_failed, []() -> std::expected<void, Error> { throw 7; });

    REQUIRE_FALSE(result);
    CHECK(result.error() == Error::tuner_failed);
}

TEST_CASE("A fallback is the answer of an operation that threw, and only then", "[session][boundary]")
{
    CapturedLog log;
    const FaultBoundary boundary(log.logger);

    const auto answered = boundary.falling_back("read", std::vector<int>{}, [] { return std::vector<int>{1, 2}; });
    const auto fell_back = boundary.falling_back("read", std::vector<int>{9}, []() -> std::vector<int> { throw std::runtime_error("gone"); });

    CHECK(answered == std::vector<int>{1, 2});
    CHECK(fell_back == std::vector<int>{9});
    CHECK(log.text.str().find("gone") != std::string::npos);
}

TEST_CASE("An attempt says in its type that the operation threw", "[session][boundary]")
{
    CapturedLog log;
    const FaultBoundary boundary(log.logger);

    const auto value = boundary.attempting("read", [] { return 3; });
    const auto nothing = boundary.attempting("read", [] {});
    const auto faulted = boundary.attempting("read", []() -> int { throw std::runtime_error("broken"); });
    const auto faulted_void = boundary.attempting("read", [] { throw std::runtime_error("broken"); });

    CHECK(value.value() == 3);
    CHECK(nothing.has_value());
    REQUIRE_FALSE(faulted);
    REQUIRE_FALSE(faulted_void);
    CHECK(log.text.str().find("broken") != std::string::npos);
}

TEST_CASE("A boundary built from a temporary logger keeps the logger alive", "[session][boundary]")
{
    const FaultBoundary boundary(std::make_shared<spdlog::logger>("temporary"));

    const auto result = boundary.refusing("opening", Error::tuner_failed, []() -> std::expected<void, Error> { throw std::runtime_error("x"); });

    CHECK_FALSE(result);
}
