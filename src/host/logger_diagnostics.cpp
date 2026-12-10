#include "host/logger_diagnostics.hpp"

#include <utility>

namespace qvn::host {

LoggerDiagnostics::LoggerDiagnostics(std::shared_ptr<spdlog::logger> logger, application::Telemetry& telemetry,
    std::shared_ptr<application::LogFailureReporter> failures)
    : lines_(std::move(logger), failures), telemetry_(telemetry), failures_(std::move(failures))
{
}

bool LoggerDiagnostics::enabled(application::DiagnosticLevel level) const noexcept
{
    switch (level) {
    case application::DiagnosticLevel::trace:
    case application::DiagnosticLevel::debug:
    case application::DiagnosticLevel::info: return lines_.enabled(level);
    case application::DiagnosticLevel::warning:
    case application::DiagnosticLevel::error: return true;
    }
    std::unreachable();
}

void LoggerDiagnostics::write(application::DiagnosticLevel level, std::string_view site, std::string_view message) noexcept
{
    try {
        switch (level) {
        case application::DiagnosticLevel::trace:
        case application::DiagnosticLevel::debug:
        case application::DiagnosticLevel::info: lines_.record(level, site, message); return;
        case application::DiagnosticLevel::warning: telemetry_.report(application::TelemetryLevel::warning, site, message); return;
        case application::DiagnosticLevel::error: telemetry_.report(application::TelemetryLevel::error, site, message); return;
        }
        std::unreachable();
    } catch (...) {
        failures_->record();
    }
}

} // namespace qvn::host