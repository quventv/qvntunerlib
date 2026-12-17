#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

#include <catch2/catch_test_macros.hpp>
#include <spdlog/logger.h>
#include <spdlog/pattern_formatter.h>
#include <spdlog/sinks/ostream_sink.h>

#include "../support/rejecting_log_sink.hpp"
#include "application/log_failure_reporter.hpp"
#include "application/tuner.hpp"
#include "host/native_stream_diagnostic.hpp"

using namespace qvn;

namespace {

/// @brief Counts the failures it is told of.
class Failures final : public application::LogFailureReporter {
public:
    /// @inheritdoc
    void record() noexcept override { ++count; }
    /// @brief How many failures were told.
    unsigned count = 0;
};

/// @brief Wires a logger to a text stream, so a case reads what was written.
struct Written {
    /// @brief Wires the logger.
    Written() : sink(std::make_shared<spdlog::sinks::ostream_sink_mt>(output)), logger(std::make_shared<spdlog::logger>("fixture", sink))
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
};

/// @brief Writes the line a diagnostic is expected to write.
/// @param level The level.
/// @param backend The name of the backend.
/// @param outcome What happened.
/// @param detail What the receiver said, if anything.
/// @return The line, with its end.
std::string line(std::string_view level, std::string_view backend, std::string_view outcome, std::string_view detail = {})
{
    const auto said = detail.empty() ? std::string(outcome) : std::string(outcome) + ": " + std::string(detail);
    return std::string(level) + "|" + std::string(backend) + " reception: " + said + ".\n";
}

} // namespace

TEST_CASE("A stream that ended is written at debug level under the name of its backend", "[host][diagnostics]")
{
    const Written written;
    const auto failures = std::make_shared<Failures>();
    host::NativeStreamDiagnostic diagnostic("TSDuck", written.logger, failures);
    diagnostic.ended();
    CHECK(written.output.str() == line("debug", "TSDuck", "stream ended"));
    CHECK(failures->count == 0);
}

TEST_CASE("A failure is written at the level its reason has", "[host][diagnostics]")
{
    const Written written;
    host::NativeStreamDiagnostic diagnostic("SAT>IP", written.logger, std::make_shared<Failures>());
    diagnostic.failed(application::TunerError::cancelled, {});
    diagnostic.failed(application::TunerError::no_signal, {});
    diagnostic.failed(application::TunerError::failed, {});
    CHECK(written.output.str() == line("debug", "SAT>IP", application::code_of(application::TunerError::cancelled))
        + line("warning", "SAT>IP", application::code_of(application::TunerError::no_signal))
        + line("error", "SAT>IP", application::code_of(application::TunerError::failed)));
}

TEST_CASE("Each reason of failure is a condition of its own", "[host][diagnostics]")
{
    const Written written;
    written.logger->set_pattern("%s", spdlog::pattern_time_type::utc);
    host::NativeStreamDiagnostic diagnostic("TSDuck", written.logger, std::make_shared<Failures>());
    diagnostic.failed(application::TunerError::no_signal, {});
    diagnostic.failed(application::TunerError::gone, {});
    CHECK(written.output.str().contains(application::code_of(application::TunerError::no_signal)));
    CHECK(written.output.str().contains(application::code_of(application::TunerError::gone)));
    CHECK_FALSE(written.output.str().contains("reception.stream"));
}

TEST_CASE("A failure carries what the receiver said about it after its code", "[host][diagnostics]")
{
    const Written written;
    host::NativeStreamDiagnostic diagnostic("TSDuck", written.logger, std::make_shared<Failures>());
    diagnostic.failed(application::TunerError::failed, "Error opening /dev/dvb/adapter0/frontend0: Permission denied");
    diagnostic.failed(application::TunerError::busy, {});
    CHECK(written.output.str() == line("error", "TSDuck", application::code_of(application::TunerError::failed), "Error opening /dev/dvb/adapter0/frontend0: Permission denied")
        + line("info", "TSDuck", application::code_of(application::TunerError::busy)));
}

TEST_CASE("A line the logger cannot write is counted and never thrown", "[host][diagnostics]")
{
    const auto rejecting = std::make_shared<qvn::testing::RejectingLogSink>();
    const auto logger = std::make_shared<spdlog::logger>("rejecting", rejecting);
    logger->set_level(spdlog::level::trace);
    logger->set_error_handler([](const std::string&) { throw std::runtime_error("the handler failed too"); });
    const auto failures = std::make_shared<Failures>();
    host::NativeStreamDiagnostic diagnostic("USB", logger, failures);
    CHECK_NOTHROW(diagnostic.ended());
    CHECK_NOTHROW(diagnostic.failed(application::TunerError::gone, "no such device"));
    CHECK(rejecting->attempts() == 2);
    CHECK(failures->count == 2);
}

TEST_CASE("A diagnostic with no logger counts each line as a failure, and with no reporter stays silent", "[host][diagnostics]")
{
    const auto failures = std::make_shared<Failures>();
    host::NativeStreamDiagnostic without_logger("HDHomeRun", nullptr, failures);
    without_logger.ended();
    without_logger.failed(application::TunerError::busy, {});
    CHECK(failures->count == 2);
    host::NativeStreamDiagnostic alone("HDHomeRun", nullptr, nullptr);
    CHECK_NOTHROW(alone.ended());
    CHECK_NOTHROW(alone.failed(application::TunerError::busy, "device busy"));
}
