#pragma once

#include <chrono>
#include <cstddef>
#include <expected>
#include <mutex>
#include <optional>
#include <vector>

#include "application/device_inventory.hpp"
#include "application/device_log.hpp"
#include "application/device_roster.hpp"
#include "application/device_views.hpp"
#include "application/diagnostics.hpp"
#include "application/multiplex_sharing.hpp"
#include "application/signal_board.hpp"
#include "application/steady_clock.hpp"
#include "application/tuner.hpp"

namespace qvn::application {

/// @brief Lists the devices of a machine at stable positions with what each is doing.
/// @details Each call that reads the directory asks the inventory what the machine lists and merges it into the roster, so a device
/// that went away keeps its position as removed. What a device is doing is read from the tuners that are made on it, through the
/// port of the inventory that says which device a tuner is on: `ready` when none is held, `tuning` when one is held and has not locked,
/// `locked` when one is held and locked, `error` after a failure that no success followed and that the device's return did not clear.
/// Safe for any number of threads.
class DeviceDirectory final : public DeviceViews {
public:
    /// @brief Makes a directory over the parts of a session.
    /// @param inventory What lists the devices; it outlives the directory.
    /// @param sharing Who holds which tuner; it outlives the directory.
    /// @param signal What each tuner measures; it outlives the directory.
    /// @param clock The clock that paces the new attempts to list the devices after a failure; it outlives the directory.
    DeviceDirectory(const DeviceInventory& inventory, const MultiplexSharing& sharing, const SignalReadings& signal, const SteadyClock& clock)
        : inventory_(inventory), sharing_(sharing), signal_(signal), clock_(clock), tuner_failed_(sharing.view().size(), false) {}

    /// @brief The shortest time between two attempts to list the devices that a question about a tuner makes after one failed.
    static constexpr std::chrono::milliseconds retry_after{1000};

    /// @brief How long a listing answers the questions about a tuner before the next question lists the devices again, so that the
    /// device of a tuner follows a change of the devices without anyone asking for the list.
    static constexpr std::chrono::milliseconds fresh_for{2000};

    /// @brief Lists the devices.
    /// @return The devices in the order of their positions, or why the machine could not be asked.
    [[nodiscard]] std::expected<std::vector<DeviceView>, TunerError> list() const override;

    /// @brief Finds a device by its position.
    /// @details The position of the listing is the one of the listing just made; a caller that uses it later takes it as a hint, since the
    /// machine may list the devices in another order by then.
    /// @param ordinal The position in the list `list` gives.
    /// @return The device with the position of the listing, or why there is none.
    [[nodiscard]] std::expected<LocatedDevice, LocateRefusal> locate(std::size_t ordinal) const override;

    /// @brief Gets the position of the device a tuner is made on, as the last listing gave it.
    /// @details A directory that was never listed lists the devices to answer, and so does one whose last listing is older than `fresh_for`,
    /// so the answer follows a change of the devices; a listing that failed is tried again after `retry_after`.
    /// @param tuner The zero-based index of the tuner.
    /// @return The position, or nothing when the backend does not say, the machine could not be listed or the device was not kept.
    [[nodiscard]] std::optional<std::size_t> ordinal_of_tuner(std::size_t tuner) const;

    /// @brief Gives the directory a port to write what changes in the devices and why they could not be listed.
    /// @param diagnostics The port; it outlives the directory.
    void log_to(Diagnostics& diagnostics)
    {
        const std::scoped_lock lock(mutex_);
        log_.use(diagnostics);
    }

    /// @brief Records that the attempt to open or tune a tuner failed, whether or not its device was listed yet.
    /// @param tuner The zero-based index of the tuner; one the backend does not have is ignored.
    void note_failure(std::size_t tuner);

    /// @brief Records that a tuner was opened or tuned, which clears its failure.
    /// @param tuner The zero-based index of the tuner; one the backend does not have is ignored.
    void note_success(std::size_t tuner);

private:
    /// @brief Gives each device of the roster its state; the lock is held.
    /// @param entries The roster.
    /// @return The views, in the order of the roster.
    [[nodiscard]] std::vector<DeviceView> describe(const std::vector<DeviceRoster::Entry>& entries) const;
    /// @brief Takes a listing of the machine into the roster; the lock is held.
    void adopt(std::vector<TunerDevice> listed) const;
    /// @brief Notes a listing the machine refused and writes it, at Warning once a run; the lock is held.
    /// @param reason Why the machine could not be listed.
    void listing_failed(TunerError reason) const;

    const DeviceInventory& inventory_;
    const MultiplexSharing& sharing_;
    const SignalReadings& signal_;
    const SteadyClock& clock_;
    // One listing at a time, so merges follow enumerations.
    mutable std::mutex listing_;
    mutable std::optional<SteadyClock::time_point> failed_at_;
    mutable SteadyClock::time_point listed_at_{};
    // Listings cache what they learn; const calls stay const.
    mutable DeviceRoster roster_;
    mutable std::mutex mutex_;
    mutable std::vector<TunerDevice> listed_;
    mutable std::vector<std::optional<std::size_t>> tuner_ordinals_;
    mutable bool listed_once_ = false;
    mutable std::vector<bool> tuner_failed_;
    DeviceLog log_;
};

} // namespace qvn::application
