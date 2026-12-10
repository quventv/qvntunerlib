#include "host/logger_diagnostics.hpp"

#include <mutex>
#include <stdexcept>
#include <utility>

namespace qvn::host {

LoggerDiagnostics::LoggerDiagnostics(std::shared_ptr<spdlog::logger> logger, application::Telemetry& telemetry,
    std::shared_ptr<application::LogFailureReporter> failures)
    : logger_(std::move(logger)), telemetry_(telemetry), failures_(std::move(failures))
{
    if (!logger_ || !failures_) { throw std::invalid_argument("diagnostics dependencies"); }
}

bool LoggerDiagnostics::enabled(application::DiagnosticLevel level) const noexcept
{
    switch (level) {
    case application::DiagnosticLevel::trace: return logger_->should_log(spdlog::level::trace);
    case application::DiagnosticLevel::debug: return logger_->should_log(spdlog::level::debug);
    case application::DiagnosticLevel::info: return logger_->should_log(spdlog::level::info);
    case application::DiagnosticLevel::warning:
    case application::DiagnosticLevel::error: return true;
    }
    std::unreachable();
}

void LoggerDiagnostics::write(application::DiagnosticLevel level, std::string_view site, std::string_view message) noexcept
{
    try {
        switch (level) {
        case application::DiagnosticLevel::trace: log(spdlog::level::trace, site, message); return;
        case application::DiagnosticLevel::debug: log(spdlog::level::debug, site, message); return;
        case application::DiagnosticLevel::info: log(spdlog::level::info, site, message); return;
        case application::DiagnosticLevel::warning: telemetry_.report(application::TelemetryLevel::warning, site, message); return;
        case application::DiagnosticLevel::error: telemetry_.report(application::TelemetryLevel::error, site, message); return;
        }
        std::unreachable();
    } catch (...) {
        failures_->record();
    }
}

const char* LoggerDiagnostics::kept(std::string_view site)
{
    {
        const std::shared_lock lock(mutex_);
        if (const auto found = sites_.find(site); found != sites_.end()) { return found->c_str(); }
    }
    const std::unique_lock lock(mutex_);
    if (const auto found = sites_.find(site); found != sites_.end()) { return found->c_str(); }
    const auto stored = sites_.size() < maximum_sites ? site : overflow_site;
    return sites_.emplace(stored).first->c_str();
}

void LoggerDiagnostics::log(spdlog::level::level_enum level, std::string_view site, std::string_view message)
{
    const spdlog::source_loc source(kept(site), 1, "Diagnostics");
    logger_->log(source, level, "{}: {}", site, message);
}

} // namespace qvn::host
