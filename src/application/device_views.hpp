#pragma once

#include <cstddef>
#include <expected>
#include <utility>
#include <vector>

#include "application/device_inventory.hpp"
#include "application/tuner.hpp"

namespace qvn::application {

/// @brief Names what a device is doing, as the views read it.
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

/// @brief Gets the code of a status in the documents of the native interface.
/// @param status The status.
/// @return The code, with static storage.
[[nodiscard]] constexpr std::string_view code_of(DeviceStatus status) noexcept
{
    switch (status) {
    case DeviceStatus::ready: return "ready";
    case DeviceStatus::tuning: return "tuning";
    case DeviceStatus::locked: return "locked";
    case DeviceStatus::removed: return "removed";
    case DeviceStatus::error: return "error";
    }
    // A value from outside the table reads as unknown.
    return "unknown";
}

/// @brief Gets the code of a connection in the documents of the native interface.
/// @param link The connection.
/// @return The code, with static storage.
[[nodiscard]] constexpr std::string_view code_of(DeviceLink link) noexcept
{
    switch (link) {
    case DeviceLink::usb: return "usb";
    case DeviceLink::network: return "network";
    case DeviceLink::pcie: return "pcie";
    case DeviceLink::unknown: return "unknown";
    }
    // A value from outside the table reads as unknown.
    return "unknown";
}

/// @brief One position of a list of devices: a device and what it is doing.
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
        /// @brief The list has no such position.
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

/// @brief A device of the list with the position the machine listed it at, which the probes of the platform are asked with.
struct LocatedDevice {
    /// @brief The device and what it is doing.
    DeviceView view;
    /// @brief The position in the listing the machine just made.
    std::size_t position = 0;
};

/// @brief Lists the devices of a machine at positions that do not change, each with what it is doing.
class DeviceViews {
public:
    /// @brief Destroys the views.
    virtual ~DeviceViews() = default;

    /// @brief Lists the devices.
    /// @return The devices in the order of their positions, or why the machine could not be asked.
    [[nodiscard]] virtual std::expected<std::vector<DeviceView>, TunerError> list() const = 0;

    /// @brief Finds a device by its position.
    /// @param ordinal The position in the list `list` gives.
    /// @return The device with the position of the listing, or why there is none.
    [[nodiscard]] virtual std::expected<LocatedDevice, LocateRefusal> locate(std::size_t ordinal) const = 0;

protected:
    /// @brief Only a derived class makes views.
    DeviceViews() = default;
    /// @brief Makes views as a copy of others, for a derived class.
    /// @param other The views to copy.
    DeviceViews(const DeviceViews& other) = default;
    /// @brief Copies other views into these, for a derived class.
    /// @param other The views to copy.
    /// @return These views.
    DeviceViews& operator=(const DeviceViews& other) = default;
};

/// @brief Lists the devices of an inventory as they come, each ready, at the position the inventory gives it.
/// @details It keeps nothing between two calls, so a device that goes away is not listed and a position may name another device later.
class InventoryViews final : public DeviceViews {
public:
    /// @brief Makes the views of an inventory.
    /// @param inventory What lists the devices; it outlives the views.
    explicit InventoryViews(const DeviceInventory& inventory) noexcept : inventory_(inventory) {}

    /// @inheritdoc
    [[nodiscard]] std::expected<std::vector<DeviceView>, TunerError> list() const override
    {
        auto listed = inventory_.list();
        if (!listed) { return std::unexpected(listed.error()); }
        std::vector<DeviceView> views;
        views.reserve(listed->size());
        for (auto& device : *listed) { views.push_back(DeviceView{std::move(device), DeviceStatus::ready}); }
        return views;
    }

    /// @inheritdoc
    [[nodiscard]] std::expected<LocatedDevice, LocateRefusal> locate(std::size_t ordinal) const override
    {
        auto listed = inventory_.list();
        if (!listed) { return std::unexpected(LocateRefusal{LocateRefusal::Kind::inventory_failed, listed.error()}); }
        if (ordinal >= listed->size()) { return std::unexpected(LocateRefusal{LocateRefusal::Kind::unknown_device, TunerError::failed}); }
        return LocatedDevice{DeviceView{std::move((*listed)[ordinal]), DeviceStatus::ready}, ordinal};
    }

private:
    const DeviceInventory& inventory_;
};

} // namespace qvn::application
