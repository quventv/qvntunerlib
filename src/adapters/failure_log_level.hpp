#pragma once

#include <utility>

#include <spdlog/common.h>

#include "application/diagnostics.hpp"
#include "application/tuner.hpp"

namespace qvn::adapters {

/// @brief Chooses the level a reception that ended on a failure is logged at.
class FailureLogLevel final {
public:
    /// @brief Gets the level of a failure.
    /// @param reason The failure.
    /// @return Debug for a cancellation, Info for a busy tuner, Error for a fault of the software, Warning for a
    /// condition of the antenna or the device.
    [[nodiscard]] constexpr spdlog::level::level_enum of(application::TunerError reason) const noexcept
    {
        switch (diagnostic_of(reason)) {
        case application::DiagnosticLevel::trace: return spdlog::level::trace;
        case application::DiagnosticLevel::debug: return spdlog::level::debug;
        case application::DiagnosticLevel::info: return spdlog::level::info;
        case application::DiagnosticLevel::warning: return spdlog::level::warn;
        case application::DiagnosticLevel::error: return spdlog::level::err;
        }
        std::unreachable();
    }

    /// @brief Gets the level of a failure on the diagnostics port; the one choice `of` converts.
    /// @param reason The failure.
    /// @return Debug for a cancellation, Info for a busy tuner, Error for a fault of the software, Warning otherwise.
    [[nodiscard]] constexpr application::DiagnosticLevel diagnostic_of(application::TunerError reason) const noexcept
    {
        if (reason == application::TunerError::cancelled) { return application::DiagnosticLevel::debug; }
        if (reason == application::TunerError::busy) { return application::DiagnosticLevel::info; }
        return application::is_fault(reason) ? application::DiagnosticLevel::error : application::DiagnosticLevel::warning;
    }

    /// @brief Gets the level of a refusal to start a reception on a server or a bridge.
    /// @param reason The refusal.
    /// @return Info for a busy tuner; otherwise, Warning, since the other side decided it.
    [[nodiscard]] constexpr application::DiagnosticLevel of_refusal(application::TunerError reason) const noexcept
    {
        return reason == application::TunerError::busy ? application::DiagnosticLevel::info : application::DiagnosticLevel::warning;
    }
};

} // namespace qvn::adapters
