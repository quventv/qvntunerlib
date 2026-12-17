#pragma once

#include <cstddef>
#include <memory>
#include <string_view>

#include <spdlog/logger.h>

#include "adapters/spdlog_diagnostics.hpp"
#include "application/diagnostics.hpp"
#include "application/log_failure_reporter.hpp"
#include "application/telemetry.hpp"

namespace qvn::host {

/// @brief Writes the diagnostics of the application to the host logger and hands the ones that matter to the telemetry.
/// @details Trace, debug and info lines go to the logger at their own level, through the port over the logger that the
/// adapters share. A warning or an error goes to the telemetry alone, which logs it and decides what leaves the process, so
/// a line is written once and the rule of what reaches Sentry lives in one place. The repeat cap of the sink applies to
/// every site.
class LoggerDiagnostics final : public application::Diagnostics {
public:
    /// @brief The most distinct sites kept; see `SpdlogDiagnostics`.
    static constexpr std::size_t maximum_sites = adapters::SpdlogDiagnostics::maximum_sites;

    /// @brief The site a line is written under once the set is full.
    static constexpr std::string_view overflow_site = adapters::SpdlogDiagnostics::overflow_site;

    /// @brief Binds the port to the logger and the telemetry of the host.
    /// @param logger The logger that takes trace, debug and info lines.
    /// @param telemetry The telemetry that takes warnings and errors; it outlives this object.
    /// @param failures The reporter of an exception that escaped the logger or the telemetry.
    /// @exception std::invalid_argument The logger or the reporter is null.
    LoggerDiagnostics(std::shared_ptr<spdlog::logger> logger, application::Telemetry& telemetry,
        std::shared_ptr<application::LogFailureReporter> failures);

    /// @inheritdoc
    [[nodiscard]] bool enabled(application::DiagnosticLevel level) const noexcept override;

protected:
    /// @inheritdoc
    void write(application::DiagnosticLevel level, std::string_view site, std::string_view message) noexcept override;

private:
    /// @brief Writes the trace, debug and info lines.
    adapters::SpdlogDiagnostics lines_;
    /// @brief Takes the warnings and the errors.
    application::Telemetry& telemetry_;
    /// @brief Takes the exceptions that escaped.
    std::shared_ptr<application::LogFailureReporter> failures_;
};

} // namespace qvn::host