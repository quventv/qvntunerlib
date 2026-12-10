#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <spdlog/spdlog.h>
#include <string_view>
#include <utility>

#include "application/diagnostics.hpp"

namespace qvn::adapters {

/// @brief Writes the diagnostics of a component to an spdlog logger, for a bridge that has no host to take them.
class SpdlogDiagnostics final : public application::Diagnostics {
public:
    /// @brief Makes the port of a logger.
    /// @param logger Takes the lines; a precondition, it is not null.
    explicit SpdlogDiagnostics(std::shared_ptr<spdlog::logger> logger) noexcept : logger_(std::move(logger)) {}

    /// @inheritdoc
    [[nodiscard]] bool enabled(application::DiagnosticLevel level) const noexcept override { return logger_->should_log(level_of(level)); }

    /// @brief Gets how many lines the logger refused by throwing.
    /// @return The count.
    [[nodiscard]] std::uint64_t refused() const noexcept { return refused_.load(); }

protected:
    /// @inheritdoc
    void write(application::DiagnosticLevel level, std::string_view site, std::string_view message) noexcept override
    {
        try {
            logger_->log(level_of(level), "{}: {}", site, message);
        } catch (...) {
            refused_.fetch_add(1);
        }
    }

private:
    [[nodiscard]] static spdlog::level::level_enum level_of(application::DiagnosticLevel level) noexcept
    {
        switch (level) {
        case application::DiagnosticLevel::trace: return spdlog::level::trace;
        case application::DiagnosticLevel::debug: return spdlog::level::debug;
        case application::DiagnosticLevel::info: return spdlog::level::info;
        case application::DiagnosticLevel::warning: return spdlog::level::warn;
        case application::DiagnosticLevel::error: return spdlog::level::err;
        }
        std::unreachable();
    }

    std::shared_ptr<spdlog::logger> logger_;
    std::atomic<std::uint64_t> refused_{0};
};

} // namespace qvn::adapters