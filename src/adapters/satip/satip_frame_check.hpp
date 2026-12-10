#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

#include "adapters/packetinput/packet_batch.hpp"
#include "application/diagnostics.hpp"
#include "application/drop_report.hpp"

namespace qvn::adapters {

/// @brief Keeps the whole frames of a SAT>IP stream and counts the others.
/// @details Kept: whole, non-empty, whole transport packets. Not thread-safe.
class SatIpFrameCheck final {
public:
    /// @brief Checks one frame.
    /// @param buffer Receive buffer.
    /// @param size Received bytes.
    /// @param truncated Bytes that did not fit.
    /// @return `true` when kept; otherwise counted as dropped.
    [[nodiscard]] bool keeps(std::span<const std::uint8_t> buffer, std::size_t size, std::size_t truncated) noexcept
    {
        const bool whole = truncated == 0 && size > 0 && size <= buffer.size() && PacketBatch().aligned(buffer.first(size));
        if (!whole) { ++dropped_; }
        return whole;
    }

    /// @brief Gets the dropped frame count.
    /// @return The count.
    [[nodiscard]] std::uint64_t dropped() const noexcept { return dropped_; }

    /// @brief Warns of the frames dropped since the last warning, when due.
    /// @param diagnostics Takes the warning.
    /// @param now Current instant.
    void tell(application::Diagnostics& diagnostics, application::DropReport::Clock::time_point now)
    {
        if (const auto fresh = report_.due(dropped_, now)) {
            diagnostics.warning("satip.frames", "{} received frames were dropped: empty, truncated or not whole transport packets.", *fresh);
        }
    }

private:
    std::uint64_t dropped_ = 0;
    application::DropReport report_;
};

} // namespace qvn::adapters