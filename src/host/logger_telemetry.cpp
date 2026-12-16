#include "host/logger_telemetry.hpp"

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
        switch (level) {
        case application::TelemetryLevel::warning:
            logger_->log(source, spdlog::level::warn, "{}: {}", site, message);
            return;
        case application::TelemetryLevel::error:
            logger_->log(source, spdlog::level::err, "{}: {}", site, message);
            return;
        case application::TelemetryLevel::info:
            logger_->log(source, spdlog::level::info, "{}: {}", site, message);
            return;
        }
        logger_->warn("Unknown telemetry level.");
    } catch (...) {
        failures_->record();
    }
}

} // namespace qvn::host
