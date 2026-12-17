#pragma once

#include "application/diagnostics.hpp"
#include "application/teletext/teletext_sessions.hpp"

namespace qvn::application::teletext {

/// @brief Writes what the decoder of an ended session counted as one line at Debug.
class TeletextReportLog final : public TeletextSessionObserver {
public:
    /// @brief Binds the port.
    /// @param diagnostics Takes the lines; it must outlive this object.
    explicit TeletextReportLog(Diagnostics& diagnostics) noexcept : diagnostics_(diagnostics) {}

    /// @inheritdoc
    void ended(const TeletextSessionReport& report) override
    {
        diagnostics_.debug("teletext.report", "Teletext of channel {} ended: {} transport packets, {} malformed, {} pages, {} bytes skipped.", report.channel,
            report.stats.read.transport_packets, report.stats.read.malformed_transport_packets, report.stats.assembly.pages, report.stats.skipped_bytes);
    }

private:
    /// @brief Takes the lines.
    Diagnostics& diagnostics_;
};

} // namespace qvn::application::teletext