#pragma once

#include <spdlog/common.h>

#include "qvntuner/error.hpp"

namespace qvn::host {

/// @brief Chooses the level the host logs at when its session cannot be opened.
class RefusalLogLevel final {
public:
    /// @brief Gets the level of a refusal to open.
    /// @param refusal The refusal.
    /// @return Warning for a tuner that is held or absent; otherwise, Error.
    [[nodiscard]] constexpr spdlog::level::level_enum of(qvntuner::Error refusal) const noexcept
    {
        const bool device_condition = refusal == qvntuner::Error::tuner_busy || refusal == qvntuner::Error::tuner_gone;
        return device_condition ? spdlog::level::warn : spdlog::level::err;
    }
};

} // namespace qvn::host
