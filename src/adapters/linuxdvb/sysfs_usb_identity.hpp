#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string_view>
#include <utility>

#include "adapters/linuxdvb/frontend_node.hpp"

namespace qvn::adapters::linuxdvb {

/// @brief The USB identifiers of the device a frontend stands on.
struct UsbIdentity {
    /// @brief The USB vendor.
    std::uint16_t vendor;
    /// @brief The USB product.
    std::uint16_t product;
};

/// @brief Reads the USB identifiers of the device behind a frontend from the kernel's class folder of the DVB interface.
/// @details A frontend that stands on a PCI card or on a device the kernel does not describe in this way has no identifiers
/// here; that is an answer, not a failure.
class SysfsUsbIdentity final {
public:
    /// @brief The class folder of the DVB interface on a Linux system.
    static constexpr std::string_view kernel_root = "/sys/class/dvb";

    /// @brief Makes a reader.
    /// @param root The class folder that holds one `dvb<adapter>.frontend<frontend>` folder per frontend.
    explicit SysfsUsbIdentity(std::filesystem::path root) : root_(std::move(root)) {}

    /// @brief Reads the identifiers of the device behind a frontend.
    /// @param node The frontend.
    /// @return The identifiers, or nothing when the frontend has no folder, no identifier file or an identifier that is not
    /// four hexadecimal digits.
    [[nodiscard]] std::optional<UsbIdentity> read(const FrontendNode& node) const;

private:
    std::filesystem::path root_;
};

} // namespace qvn::adapters::linuxdvb
