#include <chrono>
#include <cstddef>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <spdlog/logger.h>
#include <spdlog/pattern_formatter.h>
#include <spdlog/sinks/ostream_sink.h>

#include "../support/rejecting_log_sink.hpp"
#include "application/log_failure_reporter.hpp"
#include "application/telemetry.hpp"
#include "host/logger_diagnostics.hpp"
#include "host/repeat_log_sink.hpp"

using namespace qvn;
using namespace std::chrono_literals;

namespace {

/// @brief Keeps what the telemetry was told.
class Notices final : public application::Telemetry {
public:
    /// @brief One report.
    struct Notice {
        /// @brief The level.
        application::TelemetryLevel level;
        /// @brief The place the report came from.
        std::string site;
        /// @brief The text.
        std::string message;
    };

    /// @inheritdoc
    void report(application::TelemetryLevel level, std::string_view site, std::string_view message) override
    {
        if (refuse) { throw std::runtime_error("telemetry unavailable"); }
        notices.push_back({level, std::string(site), std::string(message)});
    }

    /// @brief The reports, in order.
    std::vector<Notice> notices;
    /// @brief Whether a report throws.
    bool refuse = false;
};

/// @brief Counts the failures it is told of.
class Failures final : public application::LogFailureReporter {
public:
    /// @inheritdoc
    void record() noexcept override { ++count; }
    /// @brief How many failures were told.
    unsigned count = 0;
};

/// @brief Wires a logger to a text stream, so a case reads what was written.
struct Fixture {
    /// @brief Wires the logger, the notices and the diagnostics.
    Fixture() : sink(std::make_shared<spdlog::sinks::ostream_sink_mt>(output)), logger(std::make_shared<spdlog::logger>("fixture", sink)),
        failures(std::make_shared<Failures>()), diagnostics(logger, notices, failures)
    {
        logger->set_formatter(std::make_unique<spdlog::pattern_formatter>("%l|%v", spdlog::pattern_time_type::local, "\n"));
        logger->set_level(spdlog::level::trace);
    }

    /// @brief What the logger wrote.
    std::ostringstream output;
    /// @brief The sink over the stream.
    std::shared_ptr<spdlog::sinks::ostream_sink_mt> sink;
    /// @brief The logger.
    std::shared_ptr<spdlog::logger> logger;
    /// @brief The telemetry.
    Notices notices;
    /// @brief The failures told.
    std::shared_ptr<Failures> failures;
    /// @brief The diagnostics under test.
    host::LoggerDiagnostics diagnostics;
};

} // namespace

TEST_CASE("Trace, debug and info go to the logger at their own level and nothing reaches the telemetry", "[host][diagnostics]")
{
    Fixture fixture;

    fixture.diagnostics.trace("site.trace", "step {}", 1);
    fixture.diagnostics.debug("site.debug", "decision {}", 2);
    fixture.diagnostics.info("site.info", "life {}", 3);

    CHECK(fixture.output.str() == "trace|site.trace: step 1\ndebug|site.debug: decision 2\ninfo|site.info: life 3\n");
    CHECK(fixture.notices.notices.empty());
    CHECK(fixture.failures->count == 0);
}

TEST_CASE("A warning and an error go to the telemetry alone, so the line is written once", "[host][diagnostics]")
{
    Fixture fixture;

    fixture.diagnostics.warning("site.warning", "recovered {}", 4);
    fixture.diagnostics.error("site.error", "failed {}", 5);

    REQUIRE(fixture.notices.notices.size() == 2);
    CHECK(fixture.notices.notices[0].level == application::TelemetryLevel::warning);
    CHECK(fixture.notices.notices[0].site == "site.warning");
    CHECK(fixture.notices.notices[0].message == "recovered 4");
    CHECK(fixture.notices.notices[1].level == application::TelemetryLevel::error);
    CHECK(fixture.notices.notices[1].message == "failed 5");
    CHECK(fixture.output.str().empty());
}

TEST_CASE("A sink that throws reaches the error handler of the logger and the call returns", "[host][diagnostics]")
{
    const auto failing = std::make_shared<qvn::testing::RejectingLogSink>();
    const auto logger = std::make_shared<spdlog::logger>("failing", failing);
    logger->set_level(spdlog::level::trace);
    Notices notices;
    const auto failures = std::make_shared<Failures>();
    logger->set_error_handler([failures](const std::string&) noexcept { failures->record(); });
    host::LoggerDiagnostics diagnostics(logger, notices, failures);

    CHECK_NOTHROW(diagnostics.info("site.info", "never written"));

    CHECK(failing->attempts() == 1);
    CHECK(failures->count == 1);
}

TEST_CASE("A telemetry that throws is reported as a failure and the call returns", "[host][diagnostics]")
{
    Fixture fixture;
    fixture.notices.refuse = true;

    CHECK_NOTHROW(fixture.diagnostics.error("site.error", "lost"));
    fixture.diagnostics.info("site.after", "still works");

    CHECK(fixture.failures->count == 1);
    CHECK(fixture.output.str() == "info|site.after: still works\n");
}

TEST_CASE("A missing logger or reporter is refused", "[host][diagnostics]")
{
    Notices notices;
    const auto logger = std::make_shared<spdlog::logger>("fixture");
    const auto failures = std::make_shared<Failures>();

    CHECK_THROWS_AS(host::LoggerDiagnostics(nullptr, notices, failures), std::invalid_argument);
    CHECK_THROWS_AS(host::LoggerDiagnostics(logger, notices, nullptr), std::invalid_argument);
}

TEST_CASE("The repeat cap counts one place of the code, whatever the text", "[host][diagnostics]")
{
    std::ostringstream output;
    const auto text = std::make_shared<spdlog::sinks::ostream_sink_mt>(output);
    const auto capped = std::make_shared<host::RepeatLogSink>(std::vector<spdlog::sink_ptr>{text},
        [] { return host::RepeatGate::Clock::time_point(100s); });
    const auto logger = std::make_shared<spdlog::logger>("capped", capped);
    logger->set_formatter(std::make_unique<spdlog::pattern_formatter>("%v", spdlog::pattern_time_type::local, "\n"));
    logger->set_level(spdlog::level::trace);
    Notices notices;
    host::LoggerDiagnostics diagnostics(logger, notices, std::make_shared<Failures>());

    for (int each = 0; each < 20; ++each) { diagnostics.info("site.repeated", "line {}", each); }
    diagnostics.info("site.other", "another place");

    const auto written = output.str();
    std::size_t lines = 0;
    for (const char character : written) { lines += character == '\n' ? 1 : 0; }
    CHECK(lines == host::RepeatGate::limit + 1);
    CHECK(written.find("site.other: another place") != std::string::npos);
    CHECK(written.find("line 5") == std::string::npos);
}

TEST_CASE("A level the logger drops is not enabled and a warning or an error always is", "[host][diagnostics]")
{
    Fixture fixture;

    fixture.logger->set_level(spdlog::level::info);

    CHECK_FALSE(fixture.diagnostics.enabled(application::DiagnosticLevel::trace));
    CHECK_FALSE(fixture.diagnostics.enabled(application::DiagnosticLevel::debug));
    CHECK(fixture.diagnostics.enabled(application::DiagnosticLevel::info));
    CHECK(fixture.diagnostics.enabled(application::DiagnosticLevel::warning));
    CHECK(fixture.diagnostics.enabled(application::DiagnosticLevel::error));
    fixture.diagnostics.trace("site.trace", "dropped");
    CHECK(fixture.output.str().empty());
}

TEST_CASE("Sites past the limit share one allowance and the lines of the others still come through", "[host][diagnostics]")
{
    std::ostringstream output;
    const auto text = std::make_shared<spdlog::sinks::ostream_sink_mt>(output);
    const auto capped = std::make_shared<host::RepeatLogSink>(std::vector<spdlog::sink_ptr>{text},
        [] { return host::RepeatGate::Clock::time_point(100s); });
    const auto logger = std::make_shared<spdlog::logger>("capped", capped);
    logger->set_formatter(std::make_unique<spdlog::pattern_formatter>("%v", spdlog::pattern_time_type::local, "\n"));
    logger->set_level(spdlog::level::trace);
    Notices notices;
    host::LoggerDiagnostics diagnostics(logger, notices, std::make_shared<Failures>());

    for (std::size_t each = 0; each < host::LoggerDiagnostics::maximum_sites; ++each) {
        diagnostics.info(std::string("site.").append(std::to_string(each)).c_str(), "kept");
    }
    for (int each = 0; each < 20; ++each) { diagnostics.info(std::string("late.").append(std::to_string(each)).c_str(), "shared"); }

    std::size_t shared = 0;
    for (auto at = output.str().find("shared"); at != std::string::npos; at = output.str().find("shared", at + 1)) { ++shared; }
    CHECK(shared == host::RepeatGate::limit);
}