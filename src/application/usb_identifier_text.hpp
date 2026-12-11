#pragma once

#include <cstdint>
#include <format>
#include <optional>
#include <string>

namespace qvn::application {

/// @brief Writes a USB vendor or product identifier the way every document of the native interface does.
class UsbIdentifierText final {
public:
    /// @brief Writes an identifier as four lowercase hexadecimal digits.
    /// @param id The identifier, or nothing when the driver does not expose one.
    /// @return The digits, or nothing for no identifier and for zero, which no USB device carries.
    [[nodiscard]] std::optional<std::string> written(std::optional<std::uint16_t> id) const
    {
        if (!id || *id == 0) { return std::nullopt; }
        return std::format("{:04x}", *id);
    }
};

} // namespace qvn::application
