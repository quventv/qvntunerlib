#pragma once

#include <string_view>

#include "application/signal_board.hpp"

namespace qvn::adapters {

/// @brief Reads explicitly reported HDHomeRun signal percentages.
class HdHomeRunSignal final {
public:
    /// @brief Preserves the lock state and accepts only complete percentage fields.
    /// @param locked The device SDK's supported-lock decision.
    /// @param status The borrowed device status text.
    /// @return A reading without fabricated or clamped measures.
    [[nodiscard]] application::SignalReading read(bool locked, std::string_view status) const noexcept;
};

} // namespace qvn::adapters
