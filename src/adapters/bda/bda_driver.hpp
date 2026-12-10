#pragma once

#include <optional>
#include <string>
#include <string_view>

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

/// @brief Reads the driver of a BDA device through the device setup functions, without opening the device.
class BdaDriverReader final {
public:
    /// @brief Reads the driver of the device a path names.
    /// @param path The device path as the inventory gave it, in UTF-8.
    /// @return The driver, or nothing when the system does not know the interface.
    /// @details The family is the instance of the device itself, or its parent when the filter stands on a function of
    /// a composite device, so that the filters of one receiver share it and those of two receivers do not.
    [[nodiscard]] std::optional<BdaDriver> read(std::string_view path) const;
};

} // namespace qvn::adapters
