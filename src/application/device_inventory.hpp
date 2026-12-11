#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <vector>
#include "application/tuner.hpp"

namespace qvn::application {

/// @brief Names how a device is connected to the machine, as the backend that lists it knows.
enum class DeviceLink {
    /// @brief The device sits on a USB bus, or behind a USB host the library drives.
    usb,
    /// @brief The device is on the network.
    network,
    /// @brief The device sits on a PCI Express bus.
    pcie,
    /// @brief The backend does not say.
    unknown,
};

/// @brief Describes one tuner a machine has.
struct TunerDevice {
    /// @brief The name the machine gives the tuner.
    std::string name;
    /// @brief What else the driver says of it; may be empty.
    std::string detail;
    /// @brief The delivery systems it receives, as the standards name them.
    std::vector<std::string> systems;
    /// @brief The USB vendor, when the driver exposes a valid identifier.
    std::optional<std::uint16_t> vendor_id{};
    /// @brief The USB product, when the driver exposes a valid identifier.
    std::optional<std::uint16_t> product_id{};
    /// @brief How the backend that lists the device knows it to be connected.
    DeviceLink link = DeviceLink::unknown;
    /// @brief Tells two units of one model apart: an opaque text the backend makes from what it has, such as the bus and port of a USB
    /// device with its serial number, a path or a network address; empty when the backend has nothing better than the name.
    /// @details It is an identifier of hardware, so it stays inside the library: no document, no value of the public interfaces and no
    /// line of the log carries it.
    std::string identity{};

    /// @brief Tells whether two entries describe the same device.
    [[nodiscard]] friend bool operator==(const TunerDevice&, const TunerDevice&) = default;
};

/// @brief Lists the tuners of a machine.
class DeviceInventory {
public:
    virtual ~DeviceInventory() = default;

    /// @brief Gets the tuners present now.
    /// @return The ordered tuners, or the reason they could not be listed.
    [[nodiscard]] virtual std::expected<std::vector<TunerDevice>, TunerError> list() const = 0;

    /// @brief Says which entry of a listing a tuner of the backend is made on.
    /// @details It reads no device: the listing is the one the caller just made, so asking costs no second enumeration.
    /// @param tuner The zero-based index of the tuner.
    /// @param listed The entries `list` gave.
    /// @return The position in `listed` of the device of the tuner, or nothing when the backend does not say or the device is not
    /// listed; the default says nothing, so a tuner then belongs to no device and is never counted in the state of one.
    [[nodiscard]] virtual std::optional<std::size_t> device_of_tuner(std::size_t tuner, std::span<const TunerDevice> listed) const
    {
        static_cast<void>(tuner);
        static_cast<void>(listed);
        return std::nullopt;
    }
};

} // namespace qvn::application
