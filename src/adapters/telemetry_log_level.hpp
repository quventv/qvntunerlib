#pragma once

#include <utility>

#include <spdlog/common.h>

#include "application/telemetry.hpp"

namespace qvn::adapters {

/// @brief Chooses the level a telemetry condition is logged at.
class TelemetryLogLevel final {
public:
    /// @brief Gets the level of a condition.
    /// @param level The telemetry level.
    /// @return The level of the logger.
    [[nodiscard]] constexpr spdlog::level::level_enum of(application::TelemetryLevel level) const noexcept
    {
        switch (level) {
        case application::TelemetryLevel::info: return spdlog::level::info;
        case application::TelemetryLevel::warning: return spdlog::level::warn;
        case application::TelemetryLevel::error: return spdlog::level::err;
        }
        std::unreachable();
    }
};

} // namespace qvn::adapters
