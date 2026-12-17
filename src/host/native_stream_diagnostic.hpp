#pragma once

#include <memory>
#include <string_view>
#include <utility>

#include <spdlog/spdlog.h>

#include "adapters/failure_log_level.hpp"
#include "application/log_failure_reporter.hpp"
#include "application/stream_diagnostic.hpp"
#include "application/tuner.hpp"

namespace qvn::host {

/// @brief Reports reception outcomes without allowing logger failures to cross a worker boundary.
/// @details A line that cannot be written, or a logger that is not there, is counted by the failure reporter, and nothing leaves
/// the call: a reception thread ends its cleanup whatever the log does.
class NativeStreamDiagnostic final : public application::StreamDiagnostic {
public:
    /// @brief Makes the diagnostic of one backend.
    /// @param backend The name the lines carry; the text must outlive the diagnostic.
    /// @param logger The logger the lines go to, or null to count each one as a failure.
    /// @param failures The receiver for the lines that could not be written, or null.
    NativeStreamDiagnostic(std::string_view backend, std::shared_ptr<spdlog::logger> logger,
        std::shared_ptr<application::LogFailureReporter> failures)
        : backend_(backend), logger_(std::move(logger)), failures_(std::move(failures)) {}

    /// @inheritdoc
    void ended() noexcept override { report(spdlog::level::debug, "reception.stream", "stream ended", {}); }

    /// @inheritdoc
    void failed(application::TunerError reason, std::string_view detail) noexcept override
    {
        // Each reason is a condition; its code is literal.
        report(adapters::FailureLogLevel().of(reason), application::code_of(reason).data(), application::code_of(reason), detail);
    }

private:
    /// @brief Writes a line, or counts it as a failure when it cannot be written.
    /// @param level The level of the line.
    /// @param condition The literal that names the condition.
    /// @param outcome What happened to the stream.
    /// @param detail The detail, or empty.
    void report(spdlog::level::level_enum level, const char* condition, std::string_view outcome, std::string_view detail) noexcept
    {
        if (logger_ && written(level, condition, outcome, detail)) { return; }
        if (failures_) { failures_->record(); }
    }

    /// @brief Writes a line.
    /// @param level The level of the line.
    /// @param condition The literal that names the condition.
    /// @param outcome What happened to the stream.
    /// @param detail The detail, or empty.
    /// @return `true` if the line was written; otherwise, `false`.
    [[nodiscard]] bool written(spdlog::level::level_enum level, const char* condition, std::string_view outcome, std::string_view detail) const noexcept
    {
        try {
            const spdlog::source_loc site{condition, 1, "Reception"};
            if (detail.empty()) { logger_->log(site, level, "{} reception: {}.", backend_, outcome); }
            else { logger_->log(site, level, "{} reception: {}: {}.", backend_, outcome, detail); }
            return true;
        } catch (...) {
            return false;
        }
    }

    /// @brief The name the lines carry.
    std::string_view backend_;
    /// @brief The logger the lines go to, or null.
    std::shared_ptr<spdlog::logger> logger_;
    /// @brief Counts the lines that could not be written, or null.
    std::shared_ptr<application::LogFailureReporter> failures_;
};

} // namespace qvn::host
