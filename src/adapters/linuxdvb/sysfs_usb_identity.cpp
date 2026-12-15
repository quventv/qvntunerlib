#include "adapters/linuxdvb/sysfs_usb_identity.hpp"

#include <array>
#include <charconv>
#include <cstddef>
#include <format>
#include <fstream>
#include <string_view>
#include <system_error>

namespace qvn::adapters::linuxdvb {

namespace {

/// @brief The digits of an identifier the kernel writes.
constexpr std::size_t identifier_digits = 4;

/// @brief Reads one identifier file.
/// @param file The file; the kernel writes four hexadecimal digits and a line end.
/// @return The identifier, or nothing when the file is absent, unreadable or holds anything else.
std::optional<std::uint16_t> identifier_in(const std::filesystem::path& file)
{
    std::ifstream stream(file);
    // One byte beyond the digits and the line end, so that a longer file is told from a whole one.
    std::array<char, identifier_digits + 2> text{};
    stream.read(text.data(), static_cast<std::streamsize>(text.size()));
    std::string_view read(text.data(), static_cast<std::size_t>(stream.gcount()));
    if (read.ends_with('\n')) { read.remove_suffix(1); }
    if (read.size() != identifier_digits) { return std::nullopt; }
    std::uint16_t value = 0;
    const auto* const end = read.data() + read.size();
    const auto parsed = std::from_chars(read.data(), end, value, 16);
    if (parsed.ec != std::errc{} || parsed.ptr != end) { return std::nullopt; }
    return value;
}

} // namespace

std::optional<UsbIdentity> SysfsUsbIdentity::read(const FrontendNode& node) const
{
    const auto device = root_ / std::format("dvb{}.frontend{}", node.adapter, node.frontend) / "device";
    // A driver links its device to the USB interface, whose parent holds the identifiers; one links the device itself.
    for (const auto& folder : {device, device / ".."}) {
        const auto vendor = identifier_in(folder / "idVendor");
        const auto product = identifier_in(folder / "idProduct");
        if (vendor && product) { return UsbIdentity{*vendor, *product}; }
    }
    return std::nullopt;
}

} // namespace qvn::adapters::linuxdvb
