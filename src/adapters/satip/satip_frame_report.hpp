#pragma once

#include <cstdint>

#include "application/diagnostics.hpp"
#include "application/drop_report.hpp"

namespace qvn::adapters {

/// @brief Warns of the frames a SAT>IP reception dropped, at most once an interval.
class SatIpFrameReport final {
public:
    /// @brief Warns of the frames dropped since the last warning, when due.
    /// @param diagnostics Takes the warning.
    /// @param dropped Frames dropped since the reception opened.
    /// @param now Current instant.
    void tell(application::Diagnostics& diagnostics, std::uint64_t dropped, application::DropReport::Clock::time_point now)
    {
        if (const auto fresh = report_.due(dropped, now)) {
            diagnostics.warning("satip.frames", "{} received frames were dropped: empty, truncated or not whole transport packets.", *fresh);
        }
    }

private:
    application::DropReport report_;
};

} // namespace qvn::adapters