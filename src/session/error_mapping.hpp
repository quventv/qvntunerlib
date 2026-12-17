#pragma once

#include "application/band_plan_error.hpp"
#include "application/channel_streams.hpp"
#include "application/device_views.hpp"
#include "application/guide_refresh.hpp"
#include "application/logo_archive.hpp"
#include "application/multiplex_sharing.hpp"
#include "application/scan_control.hpp"
#include "application/teletext/teletext_sessions.hpp"
#include "application/tuner.hpp"
#include "qvntuner/error.hpp"
#include "session/backend_catalogue.hpp"

namespace qvn::session {

/// @brief Turns the refusals of the internal roles into the one error the public interface reports.
/// @details Each overload is a switch with no default label, so an enumerator added to an internal type stops the
/// build until it is mapped here.
class ErrorMapping final {
public:
    /// @brief Maps the failure of a tuner.
    /// @param error The failure.
    /// @return The public error with the same code.
    [[nodiscard]] qvntuner::Error of(application::TunerError error) const noexcept;

    /// @brief Maps the refusal to open a channel or a recording.
    /// @param error The refusal.
    /// @return The public error with the same code.
    [[nodiscard]] qvntuner::Error of(application::ChannelOpenError error) const noexcept;

    /// @brief Maps the refusal to start a scan.
    /// @param error The refusal.
    /// @return The public error with the same code.
    [[nodiscard]] qvntuner::Error of(application::ScanStartError error) const noexcept;

    /// @brief Maps the refusal to lease a tuner.
    /// @param error The refusal.
    /// @return The public error with the same code.
    [[nodiscard]] qvntuner::Error of(application::LeaseError error) const noexcept;

    /// @brief Maps the refusal to make a backend.
    /// @param refusal The refusal.
    /// @return `Error::unknown_backend` for a name that is not held, `Error::backend_unavailable` for a backend that was not made.
    [[nodiscard]] qvntuner::Error of(BackendRefusal refusal) const noexcept;

    /// @brief Maps the refusal to start a refresh of the guide.
    /// @param error The refusal.
    /// @return The public error with the same code.
    [[nodiscard]] qvntuner::Error of(application::GuideRefreshStartError error) const noexcept;

    /// @brief Maps the refusal to open the teletext of a channel.
    /// @param error The refusal.
    /// @return The public error with the same code.
    [[nodiscard]] qvntuner::Error of(application::teletext::TeletextOpenError error) const noexcept;

    /// @brief Maps the refusal of the archive of logos.
    /// @param error The refusal.
    /// @return The public error with the same code; `Error::tuner_failed` for a failure of the storage.
    [[nodiscard]] qvntuner::Error of(application::LogoError error) const noexcept;

    /// @brief Maps the refusal to find a device by its position.
    /// @param refusal The refusal.
    /// @return `Error::unknown_device` for a position the list does not have, `Error::tuner_gone` for a device that is removed, or
    /// the error of the enumeration that failed.
    [[nodiscard]] qvntuner::Error of(const application::LocateRefusal& refusal) const noexcept;

    /// @brief Maps the refusal of a plan or a plan table.
    /// @param error The refusal.
    /// @return `Error::unknown_plan` for a plan that is not in the table, `Error::invalid_plan_table` for every other refusal.
    [[nodiscard]] qvntuner::Error of(application::BandPlanError error) const noexcept;
};

} // namespace qvn::session
