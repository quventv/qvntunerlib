#pragma once

#include <optional>

#include "application/stream_counters.hpp"
#include "application/tuner.hpp"

namespace qvn::adapters {

/// @brief Names why a scan read no programme table.
class UntabledScan final {
public:
    /// @brief Gets the refusal of the scan.
    /// @param reported The failure TSDuck reported, or nothing when it reported none.
    /// @param received What the scan received.
    /// @return `TunerError::no_service_table` when packets arrived and no cause other than silence was reported; otherwise, the
    /// reported failure, `TunerError::no_signal` when there is none.
    [[nodiscard]] constexpr application::TunerError reason(std::optional<application::TunerError> reported,
        const application::StreamCounts& received) const noexcept
    {
        const auto named = reported.value_or(application::TunerError::no_signal);
        return named == application::TunerError::no_signal && received.bytes != 0 ? application::TunerError::no_service_table : named;
    }
};

} // namespace qvn::adapters
