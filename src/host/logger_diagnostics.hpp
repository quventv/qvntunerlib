#pragma once

#include <cstddef>
#include <functional>
#include <memory>
#include <set>
#include <shared_mutex>
#include <string>
#include <string_view>

#include <spdlog/logger.h>

#include "application/diagnostics.hpp"
#include "application/log_failure_reporter.hpp"
#include "application/telemetry.hpp"

namespace qvn::host {

/// @brief Writes the diagnostics of the application to the host logger and hands the ones that matter to the telemetry.
/// @details Trace, debug and info lines go to the logger at their own level. A warning or an error goes to the telemetry
/// alone, which logs it and decides what leaves the process, so a line is written once and the rule of what reaches
/// Sentry lives in one place. The repeat cap of the sink applies to every site.
///
/// The logger receives each site as the file name of a source location, which holds a pointer: the sites are kept in a set
/// this object owns, so the pointers live as long as the object. A logger that queues its lines must be drained before the
/// object is destroyed; the logger of the host writes in the calling thread.
class LoggerDiagnostics final : public application::Diagnostics {
public:
    /// @brief The most distinct sites kept; a line of a later site is written under one shared site, so a message
    /// passed as a site by mistake cannot make the set grow without end.
    static constexpr std::size_t maximum_sites = 1024;

    /// @brief The site a line is written under once the set is full.
    static constexpr std::string_view overflow_site = "diagnostics.overflow";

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
    /// @brief Gets the stored copy of a site.
    /// @param site The site.
    /// @return A pointer to a terminated copy that lives as long as this object; the shared overflow site when the set is full.
    /// @exception std::bad_alloc The copy could not be made.
    [[nodiscard]] const char* kept(std::string_view site);

    /// @brief Writes a line to the logger.
    /// @param level The level of the logger.
    /// @param site The site.
    /// @param message The text.
    void log(spdlog::level::level_enum level, std::string_view site, std::string_view message);

    std::shared_ptr<spdlog::logger> logger_;
    application::Telemetry& telemetry_;
    std::shared_ptr<application::LogFailureReporter> failures_;
    mutable std::shared_mutex mutex_;
    std::set<std::string, std::less<>> sites_;
};

} // namespace qvn::host
