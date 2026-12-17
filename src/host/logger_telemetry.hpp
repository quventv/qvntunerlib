#pragma once

#include <memory>

#include <spdlog/logger.h>

#include "application/telemetry.hpp"
#include "application/log_failure_reporter.hpp"

namespace qvn::host {

/// @brief Sends application conditions through the host's logging pipeline.
class LoggerTelemetry final : public application::Telemetry {
public:
    /// @brief Binds the application role to the running host's logger.
    /// @param logger The logger receiving condition sites and messages.
    /// @param failures The reporter for an exception escaping the logger.
    LoggerTelemetry(std::shared_ptr<spdlog::logger> logger, std::shared_ptr<application::LogFailureReporter> failures);

    /// @inheritdoc
    void report(application::TelemetryLevel level, std::string_view site, std::string_view message) noexcept override;

private:
    /// @brief Takes the lines of the conditions.
    std::shared_ptr<spdlog::logger> logger_;
    /// @brief Takes the exceptions that escaped the logger.
    std::shared_ptr<application::LogFailureReporter> failures_;
};

} // namespace qvn::host
