#pragma once

#include <spdlog/common.h>

#include "adapters/failure_log_level.hpp"
#include "qvntuner/error.hpp"

namespace qvn::host {

/// @brief Chooses the level the host logs at when its session cannot be opened.
class RefusalLogLevel final {
public:
    /// @brief Gets the level of a refusal to open.
    /// @param refusal The refusal.
    /// @return The level of the reception failure the refusal stands for.
    [[nodiscard]] constexpr spdlog::level::level_enum of(qvntuner::Error refusal) const noexcept
    {
        return adapters::FailureLogLevel().of(reason_of(refusal));
    }

private:
    /// @brief Gets the reception failure of a refusal; any refusal not about the device is a fault.
    /// @param refusal The refusal.
    /// @return The failure.
    [[nodiscard]] constexpr application::TunerError reason_of(qvntuner::Error refusal) const noexcept
    {
        if (refusal == qvntuner::Error::tuner_busy) { return application::TunerError::busy; }
        return refusal == qvntuner::Error::tuner_gone ? application::TunerError::gone : application::TunerError::failed;
    }
};

} // namespace qvn::host
