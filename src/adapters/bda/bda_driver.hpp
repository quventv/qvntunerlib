#pragma once

#include <cstdint>
#include <expected>
#include <string>
#include <string_view>
#include <utility>

namespace qvn::adapters {

/// @brief What the system says of the driver of a BDA device.
struct BdaDriver {
    /// @brief The provider the driver package names, such as the maker of the receiver.
    std::string provider;
    /// @brief The version of the driver package, as the package writes it.
    std::string version;
    /// @brief Names the device that all the filters of one receiver stand on; empty when it cannot be told.
    std::string family;
};

/// @brief Names the step at which the driver of a device could not be read.
enum class BdaDriverStep {
    /// @brief The device path is empty or not valid text.
    interface_path,
    /// @brief The set that holds the interface could not be made.
    device_set,
    /// @brief The system holds no interface of that name, with or without the reference string of the filter.
    open_interface,
    /// @brief The interface names no device node.
    device_node,
};

/// @brief Gets the stable name of a step, for the line that tells where a driver could not be read.
/// @param step The step.
/// @return The name, such as `open_interface`.
[[nodiscard]] constexpr std::string_view code_of(BdaDriverStep step) noexcept
{
    switch (step) {
    case BdaDriverStep::interface_path: return "interface_path";
    case BdaDriverStep::device_set: return "device_set";
    case BdaDriverStep::open_interface: return "open_interface";
    case BdaDriverStep::device_node: return "device_node";
    }
    std::unreachable();
}

/// @brief Says where the driver of a device could not be read and what the system answered.
struct BdaDriverError {
    /// @brief The step that failed.
    BdaDriverStep step;
    /// @brief The error code of the call that failed, as the system gave it.
    std::uint32_t code;
};

/// @brief Reads the driver of a BDA device through the device setup functions, without opening the device.
class BdaDriverReader final {
public:
    /// @brief Reads the driver of the device a path names.
    /// @param path The device path as the inventory gave it, in UTF-8.
    /// @return The driver, or the step that failed with the system's error code.
    /// @details The interface is asked for by the symbolic link the path holds, with the reference string of the filter, and then
    /// by the link without it. The family is the instance of the device itself, or its parent when the filter stands on a function of
    /// a composite device, so that the filters of one receiver share it and those of two receivers do not.
    [[nodiscard]] std::expected<BdaDriver, BdaDriverError> read(std::string_view path) const;
};

} // namespace qvn::adapters