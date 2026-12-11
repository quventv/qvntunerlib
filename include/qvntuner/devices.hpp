#pragma once

/// @file
/// @brief Defines the state and the connection of a device, which the list of devices and the passport carry.

#include <string_view>

namespace qvntuner {

/// @brief Tells what a device is doing.
/// @details The state is read when the list is asked for. A device whose tuners hold different states reads as the most
/// advanced one, in the order `ready`, `tuning`, `locked`.
enum class DeviceState {
    /// @brief The device is present and none of its tuners is held.
    ready,
    /// @brief A tuner of the device is held and has not locked yet.
    tuning,
    /// @brief A tuner of the device is held and locked.
    locked,
    /// @brief The device was listed before and the system no longer lists it. It keeps its position until it is connected again.
    removed,
    /// @brief The device is listed and the last attempt to open or tune it failed; the next success clears it.
    error,
};

/// @brief Gets the code of a state in the documents of the HTTP interface.
/// @param state The state.
/// @return The code, with static storage; `unknown` for a value this version does not name.
[[nodiscard]] constexpr std::string_view code_of(DeviceState state) noexcept
{
    switch (state) {
    case DeviceState::ready: return "ready";
    case DeviceState::tuning: return "tuning";
    case DeviceState::locked: return "locked";
    case DeviceState::removed: return "removed";
    case DeviceState::error: return "error";
    }
    return "unknown";
}

/// @brief Tells how a device is connected to the machine.
enum class DeviceConnection {
    /// @brief The device sits on a USB bus, or behind a USB host the library drives.
    usb,
    /// @brief The device is on the network, such as an HDHomeRun or a SAT>IP server.
    network,
    /// @brief The device sits on a PCI Express bus.
    pcie,
    /// @brief The platform does not say, or the bus is none of the others.
    unknown,
};

/// @brief Gets the code of a connection in the documents of the HTTP interface.
/// @param connection The connection.
/// @return The code, with static storage; `invalid` for a value this version does not name, which `unknown` is not.
[[nodiscard]] constexpr std::string_view code_of(DeviceConnection connection) noexcept
{
    switch (connection) {
    case DeviceConnection::usb: return "usb";
    case DeviceConnection::network: return "network";
    case DeviceConnection::pcie: return "pcie";
    case DeviceConnection::unknown: return "unknown";
    }
    return "invalid";
}

} // namespace qvntuner
