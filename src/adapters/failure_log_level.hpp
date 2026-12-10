#pragma once

#include <spdlog/common.h>

#include "application/tuner.hpp"

namespace qvn::adapters {

/// @brief Chooses the level a reception that ended on a failure is logged at.
class FailureLogLevel final {
public:
    /// @brief Gets the level of a failure.
    /// @param reason The failure.
    /// @return Debug for a cancellation, Error for a fault of the software, Warning for a condition of the antenna or
    /// the device.
    [[nodiscard]] constexpr spdlog::level::level_enum of(application::TunerError reason) const noexcept
    {
        if (reason == application::TunerError::cancelled) { return spdlog::level::debug; }
        return application::is_fault(reason) ? spdlog::level::err : spdlog::level::warn;
    }
};

} // namespace qvn::adapters
