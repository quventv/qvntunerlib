#include "host/logger_diagnostics.hpp"

#include <stdexcept>
#include <string>
#include <utility>

namespace qvn::host {

namespace {

/// @brief Gets the level of the logger a line below warning is written at.
/// @param level A level below warning.
/// @return The level of the logger.
spdlog::level::level_enum logger_level(application::DiagnosticLevel level) noexcept
{
    switch (level) {
    case application::DiagnosticLevel::trace: return spdlog::level::trace;
    case application::DiagnosticLevel::debug: return spdlog::level::debug;
    case application::DiagnosticLevel::info: return spdlog::level::info;
    case application::DiagnosticLevel::warning:
    case application::DiagnosticLevel::error: return spdlog::level::warn;
    }
    std::unreachable();
}

} // namespace

LoggerDiagnostics::LoggerDiagnostics(std::shared_ptr<spdlog::logger> logger, application::Telemetry& telemetry,
    std::shared_ptr<application::LogFailureReporter> failures)
    : logger_(std::move(logger)), telemetry_(telemetry), failures_(std::move(failures))
{
    if (!logger_ || !failures_) { throw std::invalid_argument("diagnostics dependencies"); }
}

void LoggerDiagnostics::write(application::DiagnosticLevel level, std::string_view site, std::string_view message) noexcept
{
    try {
        switch (level) {
        case application::DiagnosticLevel::warning:
            telemetry_.report(application::TelemetryLevel::warning, site, message);
            return;
        case application::DiagnosticLevel::error:
            telemetry_.report(application::TelemetryLevel::error, site, message);
            return;
        case application::DiagnosticLevel::trace:
        case application::DiagnosticLevel::debug:
        case application::DiagnosticLevel::info: {
            // The site stands in for the file, so the repeat cap counts one place of the code.
            const std::string location(site);
            const spdlog::source_loc source(location.c_str(), 1, "Diagnostics");
            logger_->log(source, logger_level(level), "{}: {}", site, message);
            return;
        }
        }
        std::unreachable();
    } catch (...) {
        failures_->record();
    }
}

} // namespace qvn::host
