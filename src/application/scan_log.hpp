#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>

#include "application/diagnostics_slot.hpp"
#include "application/scan_control.hpp"
#include "application/scan_use_case.hpp"

namespace qvn::application {

/// @brief Words how a scan starts and ends, each outcome at its level.
class ScanLog final {
public:
    /// @brief Sends the lines written from now on to a port.
    /// @param diagnostics The port; it outlives the log.
    void use(Diagnostics& diagnostics) noexcept { slot_.use(diagnostics); }

    /// @brief Writes that a scan was not started: at Warning when the tuner or another scan is in the way, at Error otherwise.
    /// @param error Why it was not started.
    void refused(ScanStartError error) const noexcept
    {
        const bool in_the_way = error == ScanStartError::already_running || error == ScanStartError::tuner_busy;
        slot_.port().say(in_the_way ? DiagnosticLevel::warning : DiagnosticLevel::error, "scan.start", "A scan was not started: {}.", code_of(error));
    }

    /// @brief Writes that a scan is under way.
    /// @param status The status the scan starts with.
    /// @param tuner The tuner it holds.
    void started(const ScanStatus& status, std::size_t tuner) const noexcept
    {
        slot_.port().info("scan.start", "Scan {} started on tuner {}: {} of {} carrier groups to ask.", status.generation, tuner,
            status.total - std::min(status.asked, status.total), status.total);
    }

    /// @brief Writes that the channels of a scan were found and not kept on disk.
    /// @param channels The channels found.
    void not_saved(std::size_t channels) const noexcept
    {
        slot_.port().error("scan.persistence", "The scan found {} channels and they could not be saved.", channels);
    }

    /// @brief Writes how a scan ended, with a line for each carrier group that gave no services.
    /// @param status The progress the scan reached.
    /// @param report What the scan found.
    /// @param outcome How the scan ended.
    /// @param resumable Whether the scan left a checkpoint it can resume from.
    void ended(const ScanStatus& status, const ScanReport& report, ScanOutcome outcome, bool resumable) const noexcept
    {
        for (const auto& issue : report.skipped) { skipped(issue); }
        auto& port = slot_.port();
        constexpr auto site = "scan.end";
        if (outcome == ScanOutcome::completed) {
            port.info(site, "Scan {} completed: {} services from {} carrier groups, {} groups without services.", status.generation, status.services,
                status.total, report.skipped.size());
        } else if (outcome == ScanOutcome::nothing_found) {
            port.warning(site, "Scan {} asked {} carrier groups and found no channel.", status.generation, status.total);
        } else if (!resumable) {
            port.error(site, "Scan {} failed after {} of {} carrier groups and cannot be resumed.", status.generation, status.asked, status.total);
        } else if (report.tuner_left()) {
            port.warning(site, "Scan {} lost its tuner after {} of {} carrier groups.", status.generation, status.asked, status.total);
        } else {
            port.info(site, "Scan {} was interrupted after {} of {} carrier groups.", status.generation, status.asked, status.total);
        }
    }

private:
    /// @brief Writes a carrier group that gave no services: at Debug without signal, at Warning for any other cause but a stop.
    /// @param issue The group and why it failed.
    void skipped(const ScanIssue& issue) const noexcept
    {
        const auto hertz = issue.multiplex.frequency.hertz();
        if (issue.reason == TunerError::no_signal) {
            slot_.port().debug("scan.carrier", "No signal at {} Hz.", hertz);
        } else if (issue.reason != TunerError::cancelled) {
            slot_.port().warning("scan.carrier", "The carrier at {} Hz gave no services: {}.", hertz, code_of(issue.reason));
        }
    }

    DiagnosticsSlot slot_;
};

} // namespace qvn::application
