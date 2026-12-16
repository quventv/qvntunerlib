#include "host/logger_telemetry.hpp"

#include "adapters/telemetry_log_level.hpp"

#include <stdexcept>
#include <string>
#include <utility>

namespace qvn::host {

LoggerTelemetry::LoggerTelemetry(std::shared_ptr<spdlog::logger> logger, std::shared_ptr<application::LogFailureReporter> failures)
    : logger_(std::move(logger)), failures_(std::move(failures))
{
    if (!logger_ || !failures_) { throw std::invalid_argument("telemetry dependencies"); }
}

void LoggerTelemetry::report(application::TelemetryLevel level, std::string_view site, std::string_view message) noexcept
{
    try {
        const std::string location(site);
        const spdlog::source_loc source(location.c_str(), 1, "Telemetry");
        logger_->log(source, adapters::TelemetryLogLevel().of(level), "{}: {}", site, message);
    } catch (...) {
        failures_->record();
    }
}

} // namespace qvn::host
