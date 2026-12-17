#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <map>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

#include "application/device_capability_probe.hpp"
#include "application/device_passport.hpp"

namespace qvn::application {

/// @brief Names a device whose driver lists delivery systems it cannot tune.
struct DeviceQuirk {
    /// @brief The USB vendor identifier of the device.
    std::uint16_t vendor_id;
    /// @brief The USB product identifier of the device.
    std::uint16_t product_id;
    /// @brief The delivery systems the passport must not list for this device.
    std::vector<DeliverySystem> unusable;

    /// @brief Compares two quirks field by field.
    /// @return `true` if every field is equal; otherwise, `false`.
    [[nodiscard]] friend bool operator==(const DeviceQuirk&, const DeviceQuirk&) = default;
};

/// @brief Names what is wrong with a line of a quirk table.
enum class QuirkFault {
    /// @brief The first word is not four hexadecimal digits, a colon and four more.
    identifier,
    /// @brief The second word is not `without`.
    directive,
    /// @brief A delivery system is not one this library names.
    system,
    /// @brief The line names no delivery system.
    no_systems,
    /// @brief The device already has a line.
    duplicate,
    /// @brief The text, the number of lines or the number of words of a line is past what the reader takes.
    too_large,
};

/// @brief Gets the stable code of a fault.
/// @param fault The fault.
/// @return The code.
[[nodiscard]] constexpr std::string_view code_of(QuirkFault fault) noexcept
{
    switch (fault) {
    case QuirkFault::identifier: return "quirk.identifier";
    case QuirkFault::directive: return "quirk.directive";
    case QuirkFault::system: return "quirk.system";
    case QuirkFault::no_systems: return "quirk.no_systems";
    case QuirkFault::duplicate: return "quirk.duplicate";
    case QuirkFault::too_large: return "quirk.too_large";
    }
    std::unreachable();
}

/// @brief Tells which line of a quirk table was refused and why.
struct QuirkError {
    /// @brief The line, counted from 1; zero for a fault of the text as a whole.
    std::size_t line;
    /// @brief The fault.
    QuirkFault fault;

    /// @brief Compares two errors field by field.
    /// @return `true` if every field is equal; otherwise, `false`.
    [[nodiscard]] friend bool operator==(const QuirkError&, const QuirkError&) noexcept = default;
};

/// @brief Holds the quirks of known devices, one for each USB identifier pair.
class DeviceQuirkTable final {
public:
    /// @brief Adds the quirk of a device.
    /// @param quirk The quirk.
    /// @return Nothing, or `duplicate` when the device already has one; the table is then unchanged.
    [[nodiscard]] std::expected<void, QuirkFault> add(DeviceQuirk quirk);

    /// @brief Finds the quirk of a device.
    /// @param vendor_id The USB vendor identifier, if the device has one.
    /// @param product_id The USB product identifier, if the device has one.
    /// @return The quirk, or nothing when the device is not in the table or lacks an identifier.
    [[nodiscard]] std::optional<DeviceQuirk> find(std::optional<std::uint16_t> vendor_id, std::optional<std::uint16_t> product_id) const;

    /// @brief Gets how many devices the table names.
    /// @return The count.
    [[nodiscard]] std::size_t size() const noexcept { return quirks_.size(); }

private:
    std::map<std::pair<std::uint16_t, std::uint16_t>, DeviceQuirk> quirks_;
};

/// @brief Reads a quirk table from text.
/// @details One device for each line: `<vendor>:<product> <directive> <argument> ...`, the identifiers four hexadecimal digits each.
/// The one directive there is, `without`, takes the systems named as in a passport (`DVB-C`, `DVB-T2`) that the device cannot tune.
/// A `#` starts a comment; blank lines are ignored.
/// A text past `max_text_bytes`, more than `max_quirks` devices or a line of more than `max_words` words is refused.
class DeviceQuirkReader final {
public:
    /// @brief The most bytes of text the reader takes.
    static constexpr std::size_t max_text_bytes = std::size_t{64} * 1024;
    /// @brief The most devices a table holds.
    static constexpr std::size_t max_quirks = 256;
    /// @brief The most words a line holds: the identifier, `without` and a system for each system, repeated ones included.
    static constexpr std::size_t max_words = 2 + 2 * all_delivery_systems.size();

    /// @brief Reads a table.
    /// @param text The text, with `\n` or `\r\n` line ends.
    /// @return The table, or the first line that is not valid, or line zero when the text as a whole is too large.
    [[nodiscard]] std::expected<DeviceQuirkTable, QuirkError> read(std::string_view text) const;
};

/// @brief Reads the passport of a device from another probe and takes out the delivery systems its quirk names.
class QuirkedDeviceProbe final : public DeviceCapabilityProbe {
public:
    /// @brief Wraps a probe.
    /// @param inner The probe that reads the device; it must outlive this one.
    /// @param table The quirks of the known devices.
    QuirkedDeviceProbe(const DeviceCapabilityProbe& inner, DeviceQuirkTable table) : inner_(inner), table_(std::move(table)) {}

    /// @brief Tells whether the platform of the wrapped probe reads passports.
    /// @return What the wrapped probe says.
    [[nodiscard]] PassportSupport support() const noexcept override { return inner_.support(); }

    /// @brief Reads a passport and applies the quirk of the device.
    /// @param device The device.
    /// @param ordinal The position of the device in the inventory.
    /// @return What the inner probe answered; when the device has a quirk that removed a system, the passport without it and with the
    /// notice `quirk_applied`.
    [[nodiscard]] std::expected<DevicePassport, TunerError> probe(const TunerDevice& device, std::size_t ordinal) const override;

private:
    const DeviceCapabilityProbe& inner_;
    DeviceQuirkTable table_;
};

} // namespace qvn::application