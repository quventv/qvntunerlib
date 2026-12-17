#pragma once

#include <array>
#include <string_view>

#include "application/tuner.hpp"

namespace qvn::adapters {

/// @brief Maps the cause named by TSDuck to the application failure.
/// @param report The last error TSDuck reported.
/// @return The failure; `TunerError::failed` for a cause the table does not hold.
[[nodiscard]] constexpr application::TunerError tuner_error_from_report(std::string_view report) noexcept
{
    using application::TunerError;
    // An empty `then` asks for `first` alone.
    struct Known { std::string_view first; std::string_view then; TunerError error; };
    constexpr std::array known{
        Known{"cannot start DirectShow graph", {}, TunerError::busy},
        Known{"Device or resource busy", {}, TunerError::busy},
        Known{"no input DVB signal", {}, TunerError::no_signal},
        Known{"no input signal lock", {}, TunerError::no_signal},
        Known{"receive timeout on", {}, TunerError::no_signal},
        Known{"PhysicalLayerPipeId", {}, TunerError::plp_unsupported},
        Known{"physical layer pipe", {}, TunerError::plp_unsupported},
        Known{"no such device", {}, TunerError::gone},
        Known{"No such device", {}, TunerError::gone},
        Known{"device ", " not found", TunerError::gone},
        Known{"unknown tuner", {}, TunerError::gone},
        Known{"No tuner device", {}, TunerError::gone},
        Known{"error opening ", "No such file or directory", TunerError::gone},
    };
    for (const auto& each : known) {
        const auto at = report.find(each.first);
        if (at != std::string_view::npos && report.find(each.then, at + each.first.size()) != std::string_view::npos) {
            return each.error;
        }
    }
    return TunerError::failed;
}

} // namespace qvn::adapters
