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
    void ended() noexcept override { report(spdlog::level::debug, "stream ended"); }

    /// @inheritdoc
    void failed(application::TunerError reason) noexcept override
    {
        report(adapters::FailureLogLevel().of(reason), application::code_of(reason));
    }

private:
    void report(spdlog::level::level_enum level, std::string_view outcome) noexcept
    {
        if (logger_ && written(level, outcome)) { return; }
        if (failures_) { failures_->record(); }
    }

    [[nodiscard]] bool written(spdlog::level::level_enum level, std::string_view outcome) const noexcept
    {
        try {
            logger_->log(spdlog::source_loc{"reception.stream", 1, "Reception"}, level, "{} reception: {}.", backend_, outcome);
            return true;
        } catch (...) {
            return false;
        }
    }

    std::string_view backend_;
    std::shared_ptr<spdlog::logger> logger_;
    std::shared_ptr<application::LogFailureReporter> failures_;
};

} // namespace qvn::host
