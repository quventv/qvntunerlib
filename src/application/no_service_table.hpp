#pragma once

#include <string_view>

#include "application/diagnostics.hpp"
#include "application/stream_counters.hpp"
#include "application/tuner.hpp"

namespace qvn::application {

/// @brief Says that packets of a carrier arrived and no service table did within the wait of its scan, so its services are not listed.
/// @details Every scan path writes the same code and the same text, whatever reads the tables, and refuses the carrier as
/// `TunerError::no_service_table`, so a scan reports it apart from a carrier without signal.
class NoServiceTable final {
public:
    /// @brief The stable code of the line, of the refusal and of the bridge diagnostic.
    static constexpr std::string_view code = code_of(TunerError::no_service_table);

    /// @brief The text of the line; it names no device, folder or person.
    static constexpr std::string_view text = "The carrier gave no service table within the wait, so its services are not listed.";

    /// @brief Writes the warning once, with what was received.
    /// @param diagnostics The port that receives the line.
    /// @param received The bytes the scan read and the packets among them flagged as errors.
    void warn(Diagnostics& diagnostics, const StreamCounts& received) const noexcept
    {
        diagnostics.warning(code, "{} Packets received: {}, flagged as errors: {}.", text,
            received.bytes / domain::transport_packet_size, received.flagged_packets);
    }
};

} // namespace qvn::application
