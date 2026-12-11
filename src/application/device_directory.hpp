#pragma once

#include <cstddef>
#include <expected>
#include <mutex>
#include <optional>
#include <vector>

#include "application/device_inventory.hpp"
#include "application/device_roster.hpp"
#include "application/multiplex_sharing.hpp"
#include "application/signal_board.hpp"
#include "application/tuner.hpp"

namespace qvn::application {

/// @brief Names what a device is doing, as the directory reads it.
enum class DeviceStatus {
    /// @brief The device is listed and none of its tuners is held.
    ready,
    /// @brief A tuner of the device is held and has not locked.
    tuning,
    /// @brief A tuner of the device is held and locked.
    locked,
    /// @brief The machine no longer lists the device.
    removed,
    /// @brief The device is listed and the last attempt to open or tune it failed.
    error,
};

/// @brief One position of the directory: a device and what it is doing.
struct DeviceView {
    /// @brief The device as the machine listed it last; a removed device keeps what it had.
    TunerDevice device;
    /// @brief What it is doing.
    DeviceStatus status = DeviceStatus::ready;
};

/// @brief Why a device could not be found for a position.
struct LocateRefusal {
    /// @brief Names the reason.
    enum class Kind {
        /// @brief The directory has no such position.
        unknown_device,
        /// @brief The device is removed.
        gone,
        /// @brief The machine could not be asked what it lists.
        inventory_failed,
    };

    /// @brief Why.
    Kind kind = Kind::unknown_device;
    /// @brief Why the machine could not be asked, for `Kind::inventory_failed`.
    TunerError cause = TunerError::failed;
};

/// @brief A device of the directory with the position the machine listed it at, which the probes of the platform are asked with.
struct LocatedDevice {
    /// @brief The device and what it is doing.
    DeviceView view;
    /// @brief The position in the listing the machine just made.
    std::size_t position = 0;
};

/// @brief Lists the devices of a machine at stable positions with what each is doing.
/// @details Each call that reads the directory asks the inventory what the machine lists and merges it into the roster, so a device
/// that went away keeps its position as removed. What a device is doing is read from the tuners that are made on it, through the
/// port of the inventory that says which device a tuner is on: `ready` when none is held, `tuning` when one is held and has not locked,
/// `locked` when one is held and locked, `error` after a failure that no success followed. Safe for any number of threads.
class DeviceDirectory final {
public:
    /// @brief Makes a directory over the parts of a session.
    /// @param inventory What lists the devices; it outlives the directory.
    /// @param sharing Who holds which tuner; it outlives the directory.
    /// @param signal What each tuner measures; it outlives the directory.
    DeviceDirectory(const DeviceInventory& inventory, const MultiplexSharing& sharing, const SignalReadings& signal)
        : inventory_(inventory), sharing_(sharing), signal_(signal), tuner_failed_(sharing.view().size(), false) {}

    /// @brief Lists the devices.
    /// @return The devices in the order of their positions, or why the machine could not be asked.
    [[nodiscard]] std::expected<std::vector<DeviceView>, TunerError> list();

    /// @brief Finds a device by its position.
    /// @param ordinal The position in the list `list` gives.
    /// @return The device with the position of the listing, or why there is none.
    [[nodiscard]] std::expected<LocatedDevice, LocateRefusal> locate(std::size_t ordinal);

    /// @brief Gets the position of the device a tuner is made on, as the last listing gave it.
    /// @param tuner The zero-based index of the tuner.
    /// @return The position, or nothing when the backend does not say, the directory was never listed or the device was not kept.
    [[nodiscard]] std::optional<std::size_t> ordinal_of_tuner(std::size_t tuner) const;

    /// @brief Records that the attempt to open or tune a tuner failed, whether or not its device was listed yet.
    /// @param tuner The zero-based index of the tuner; one the backend does not have is ignored.
    void note_failure(std::size_t tuner);

    /// @brief Records that a tuner was opened or tuned, which clears its failure.
    /// @param tuner The zero-based index of the tuner; one the backend does not have is ignored.
    void note_success(std::size_t tuner);

private:
    [[nodiscard]] std::vector<DeviceView> describe(const std::vector<DeviceRoster::Entry>& entries);

    const DeviceInventory& inventory_;
    const MultiplexSharing& sharing_;
    const SignalReadings& signal_;
    DeviceRoster roster_;
    mutable std::mutex mutex_;
    std::vector<TunerDevice> listed_;
    std::vector<std::optional<std::size_t>> tuner_ordinals_;
    std::vector<bool> tuner_failed_;
};

} // namespace qvn::application
