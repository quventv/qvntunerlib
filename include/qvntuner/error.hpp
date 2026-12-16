#pragma once

/// @file
/// @brief Defines the error every operation of the library reports.

#include <string_view>

namespace qvntuner {

/// @brief Names why an operation did not complete.
/// @details Values are only ever added, never renamed, removed or renumbered. A caller that switches over the
/// enumeration without a default label is told by its compiler when one is added.
enum class Error {
    /// @brief An option is out of range, repeated or contradicts another.
    invalid_option,
    /// @brief No receiving backend has the name that was asked for.
    unknown_backend,
    /// @brief The receiving backend exists but could not be made, for instance because its device is missing.
    backend_unavailable,
    /// @brief No plan of the plan table has the name that was asked for.
    unknown_plan,
    /// @brief The plan table could not be read.
    invalid_plan_table,
    /// @brief The line-up holds no channel with the number that was asked for.
    unknown_channel,
    /// @brief Every tuner is held on another multiplex and none may be taken.
    tuner_busy,
    /// @brief The tuner did not lock to the multiplex.
    no_signal,
    /// @brief The tuner left, or the device was unplugged.
    tuner_gone,
    /// @brief The tuner failed for a reason this version does not name, or the session or an archive it keeps met a fault: the name is older than the later uses.
    tuner_failed,
    /// @brief The carrier needs a physical layer pipe that the request did not name.
    plp_required,
    /// @brief The device cannot select the physical layer pipe.
    plp_unsupported,
    /// @brief The operation was cancelled before it finished.
    cancelled,
    /// @brief A scan is already running.
    scan_already_running,
    /// @brief The generation counter of the scans cannot be advanced.
    scan_generation_exhausted,
    /// @brief The generation of the scan could not be stored.
    scan_persistence_refused,
    /// @brief The thread of the scan could not be created.
    scan_worker_unavailable,
    /// @brief The session offers no recording leases.
    recording_disabled,
    /// @brief The recording lease does not exist, was released, or expired.
    lease_unknown,
    /// @brief The recording lease holds a channel other than the one asked for.
    lease_channel_mismatch,
    /// @brief The list of devices has no device at the position that was asked for.
    unknown_device,
    /// @brief This platform cannot read the capabilities of the device.
    passport_unavailable,
    /// @brief A frontend of the server could not listen on its address and port.
    listen_failed,
    /// @brief A refresh of the guide is already running.
    guide_refresh_running,
    /// @brief The line-up names no carrier for a refresh of the guide to visit.
    guide_refresh_empty_lineup,
    /// @brief The thread of the guide refresh could not be created.
    guide_refresh_worker_unavailable,
    /// @brief The channel exists and its programme map lists no teletext; a number the line-up does not hold is `unknown_channel`.
    teletext_absent,
    /// @brief As many channels are open for teletext as the session allows.
    teletext_session_limit,
    /// @brief Another request has been opening the teletext of the channel for longer than the open wait.
    teletext_opening,
    /// @brief As many teletext streams or waits are open as the server allows; only a server gives it.
    teletext_busy,
    /// @brief The channel has not sent the page, or the sub-code, that was asked for.
    teletext_page_unknown,
    /// @brief A carrier of a scan is not in the grammar of a carrier, repeats another or exceeds the limit of carriers.
    invalid_carrier,
    /// @brief The text that names a service is not three decimal numbers from 0 to 65535 separated by dots.
    invalid_channel_identity,
    /// @brief The window of the guide is empty, reversed or longer than fourteen days.
    invalid_guide_window,
    /// @brief The archive holds no logo for the service.
    logo_absent,
    /// @brief The image is empty or larger than `max_logo_bytes`.
    logo_too_large,
    /// @brief The image is not a PNG, a JPEG or a WebP, as its first bytes tell, or is damaged beyond its signature.
    logo_unsupported,
    /// @brief The archive holds `max_logos` logos for other services; a logo is removed to make room, and none is dropped in its place.
    logo_store_full,
    /// @brief The session already serves the most subscriptions to events it allows, or the system could not make the thread of one.
    events_busy,
    /// @brief The selection of the components of a stream is empty, too long, repeats a selector or holds one the grammar refuses.
    invalid_component_selection,
    /// @brief Packets of a carrier arrived and no service table did within the wait of its scan.
    /// @details No function of this version returns it for a scan, whose status carries no issues; `GET /scan` names its code.
    no_service_table,
};

/// @brief Gets the stable code of an error.
/// @param error The error.
/// @return A lowercase code in the form `area.name`, the one the HTTP interface writes in its refusals, with static
/// storage. An unknown value gives `error.unknown`.
[[nodiscard]] constexpr std::string_view code_of(Error error) noexcept
{
    switch (error) {
    case Error::invalid_option: return "option.invalid";
    case Error::unknown_backend: return "backend.unknown";
    case Error::backend_unavailable: return "backend.unavailable";
    case Error::unknown_plan: return "band_plan.unknown_plan";
    case Error::invalid_plan_table: return "band_plan.invalid";
    case Error::unknown_channel: return "channel.unknown";
    case Error::tuner_busy: return "tuner.busy";
    case Error::no_signal: return "tuner.no_signal";
    case Error::tuner_gone: return "tuner.gone";
    case Error::tuner_failed: return "tuner.failed";
    case Error::plp_required: return "tuner.plp_required";
    case Error::plp_unsupported: return "tuner.plp_unsupported";
    case Error::cancelled: return "tuner.cancelled";
    case Error::scan_already_running: return "scan.already_running";
    case Error::scan_generation_exhausted: return "scan.generation_exhausted";
    case Error::scan_persistence_refused: return "scan.persistence_refused";
    case Error::scan_worker_unavailable: return "scan.worker_unavailable";
    case Error::recording_disabled: return "recording.disabled";
    case Error::lease_unknown: return "lease.unknown";
    case Error::lease_channel_mismatch: return "lease.channel_mismatch";
    case Error::unknown_device: return "device.unknown";
    case Error::passport_unavailable: return "device.passport_unavailable";
    case Error::listen_failed: return "server.listen_failed";
    case Error::guide_refresh_running: return "guide.refresh_running";
    case Error::guide_refresh_empty_lineup: return "guide.refresh_empty_lineup";
    case Error::guide_refresh_worker_unavailable: return "guide.refresh_worker_unavailable";
    case Error::teletext_absent: return "teletext.absent";
    case Error::teletext_session_limit: return "teletext.session_limit";
    case Error::teletext_opening: return "teletext.opening";
    case Error::teletext_busy: return "teletext.busy";
    case Error::teletext_page_unknown: return "teletext.page_unknown";
    case Error::invalid_carrier: return "scan.invalid_carrier";
    case Error::invalid_channel_identity: return "channel.invalid_identity";
    case Error::invalid_guide_window: return "guide.invalid_window";
    case Error::logo_absent: return "logo.absent";
    case Error::logo_too_large: return "logo.too_large";
    case Error::logo_unsupported: return "logo.unsupported";
    case Error::logo_store_full: return "logo.store_full";
    case Error::events_busy: return "events.busy";
    case Error::invalid_component_selection: return "stream.invalid_components";
    case Error::no_service_table: return "tuner.no_service_table";
    }
    return "error.unknown";
}

} // namespace qvntuner
