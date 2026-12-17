#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "adapters/carrier_limits.hpp"
#include "adapters/usbhost/usbhost_session.hpp"
#include "application/hex_text.hpp"

namespace qvn::adapters::usbhost {

using Json = nlohmann::json;

/// @brief The hexadecimal digits of a USB identifier.
inline constexpr std::size_t identifier_digits = 4;
/// @brief The deepest port path of a USB device, in hubs.
inline constexpr std::size_t deepest_port_path = 7;
/// @brief The longest serial number an identity may carry, in characters.
inline constexpr std::size_t longest_serial = 64;
/// @brief The first printable ASCII character of a serial number, the space.
inline constexpr char first_printable = 0x20;
/// @brief The last printable ASCII character of a serial number, the tilde.
inline constexpr char last_printable = 0x7E;

/// @brief Builds the tune command of the bridge for a carrier.
class BridgeCarrier final : private domain::MultiplexVisitor<std::optional<Json>> {
public:
    /// @brief Builds the command.
    /// @param mux Carrier.
    /// @return The command; nothing when the bridge does not tune it.
    [[nodiscard]] std::optional<Json> command(const domain::Multiplex& mux) { return mux.accept(*this); }

private:
    /// @inheritdoc
    std::optional<Json> visit(const domain::TerrestrialMultiplex& mux) override
    {
        if (mux.frequency().hertz() > highest_terrestrial_hertz || !std::ranges::contains(terrestrial_widths_hertz, mux.bandwidth_hertz())) {
            return std::nullopt;
        }
        Json request{{"command", "tune"}, {"delivery_system", mux.generation() == domain::TerrestrialGeneration::second ? "DVBT2" : "DVBT"},
            {"frequency_hz", mux.frequency().hertz()}, {"bandwidth_hz", mux.bandwidth_hertz()}};
        if (const auto plp = mux.plp()) {
            request["plp"] = plp->value();
        }
        return std::optional<Json>(std::in_place, std::move(request));
    }
    /// @inheritdoc
    std::optional<Json> visit(const domain::CableMultiplex& mux) override
    {
        constexpr std::uint32_t lowest_rate = 100'000;
        constexpr std::uint32_t highest_rate = 12'000'000;
        if (mux.frequency().hertz() > highest_terrestrial_hertz || mux.symbol_rate() < lowest_rate || mux.symbol_rate() > highest_rate) {
            return std::nullopt;
        }
        return std::optional<Json>(std::in_place, Json{{"command", "tune"}, {"delivery_system", "DVBC"},
            {"frequency_hz", mux.frequency().hertz()}, {"symbol_rate", mux.symbol_rate()}});
    }
    /// @inheritdoc
    std::optional<Json> visit(const domain::SatelliteMultiplex&) override { return std::nullopt; }
    /// @inheritdoc
    std::optional<Json> visit(const domain::AtscMultiplex&) override { return std::nullopt; }
};

/// @brief Reads a measure stated as whole millidecibels.
/// @param status Status from the bridge.
/// @param name Key of the measure.
/// @return The measure; nothing when absent or not a whole number.
inline std::optional<application::SignalMeasure> decibels(const Json& status, const char* name)
{
    const auto found = status.find(name);
    if (found == status.end() || !found->is_number_integer()) {
        return std::nullopt;
    }
    return application::SignalMeasure{found->get<long long>(), application::SignalUnit::millidecibel};
}

/// @brief Reads a measure stated as a percentage.
/// @param status Status from the bridge.
/// @param name Key of the measure.
/// @return The measure; nothing when absent or outside 0 to 100.
inline std::optional<application::SignalMeasure> percentage(const Json& status, const char* name)
{
    const auto found = status.find(name);
    if (found == status.end() || !found->is_number_unsigned() || found->get<std::uint64_t>() > static_cast<std::uint64_t>(application::SignalMeasure::maximum_percent)) {
        return std::nullopt;
    }
    return application::SignalMeasure{found->get<long long>(), application::SignalUnit::percent};
}

/// @brief Reads a running count of the bridge.
/// @param status Status from the bridge.
/// @param name Key of the count.
/// @return The count; nothing when absent (a bridge that predates it) or not a whole number.
inline std::optional<std::uint64_t> count_of(const Json& status, const char* name)
{
    const auto found = status.find(name);
    if (found == status.end() || !found->is_number_unsigned()) {
        return std::nullopt;
    }
    return found->get<std::uint64_t>();
}

/// @brief Delivery systems this client knows, by bridge name.
inline constexpr std::array<std::pair<std::string_view, application::DeliverySystem>, 3> bridge_systems{{
    {"DVBT", application::DeliverySystem::dvb_t}, {"DVBT2", application::DeliverySystem::dvb_t2}, {"DVBC", application::DeliverySystem::dvb_c}}};

/// @brief Reads the known delivery systems of a list of names.
/// @param list Names from the bridge.
/// @return The known systems, in list order.
inline std::vector<application::DeliverySystem> systems_of(const Json& list)
{
    std::vector<application::DeliverySystem> received;
    for (const auto& name : list) {
        if (!name.is_string()) { continue; }
        const std::string_view text = name.get_ref<const std::string&>();
        const auto known = std::ranges::find_if(bridge_systems, [text](const auto& row) { return text == row.first; });
        if (known != bridge_systems.end()) {
            received.push_back(known->second);
        }
    }
    return received;
}

/// @brief Reads a limit with both ends.
/// @param owner Object holding the limit.
/// @param key Key of the limit.
/// @return The range; nothing when an end is missing, not whole or out of order.
inline std::optional<application::ValueRange> range_of(const Json& owner, const char* key)
{
    const auto found = owner.find(key);
    if (found == owner.end() || !found->is_object()) { return std::nullopt; }
    const auto low = found->find("min");
    const auto high = found->find("max");
    if (low == found->end() || high == found->end() || !low->is_number_unsigned() || !high->is_number_unsigned()) { return std::nullopt; }
    const auto lowest = low->get<std::uint64_t>();
    const auto highest = high->get<std::uint64_t>();
    if (lowest > highest) { return std::nullopt; }
    return application::ValueRange{lowest, highest};
}

/// @brief Reads a USB identifier written as four hexadecimal digits.
/// @param owner Object holding the identifier.
/// @param key Key of the identifier.
/// @return The identifier; nothing when absent or malformed.
inline std::optional<std::uint16_t> identifier_of(const Json& owner, const char* key)
{
    const auto found = owner.find(key);
    if (found == owner.end() || !found->is_string()) { return std::nullopt; }
    const auto text = found->get<std::string>();
    if (text.size() != identifier_digits) { return std::nullopt; }
    return application::HexText(text).as<std::uint16_t>();
}

/// @brief Reads a boolean flag.
/// @param owner Object holding the flag.
/// @param key Key of the flag.
/// @return The flag; nothing when absent or not a boolean.
inline std::optional<bool> flag_of(const Json& owner, const char* key)
{
    const auto found = owner.find(key);
    if (found == owner.end() || !found->is_boolean()) { return std::nullopt; }
    return found->get<bool>();
}

/// @brief Reads a number that fits a byte.
/// @param value The JSON value.
/// @return The number; nothing when the value is no whole number from 0 to 255.
inline std::optional<std::uint8_t> byte_of(const Json& value)
{
    if (!value.is_number_unsigned() || !std::in_range<std::uint8_t>(value.get<std::uint64_t>())) { return std::nullopt; }
    return static_cast<std::uint8_t>(value.get<std::uint64_t>());
}

/// @brief Tells whether a serial number can be part of an identity: printable ASCII, no colon, one to 64 characters.
/// @param serial The text the bridge states.
/// @return Whether it can; a colon would make the form `usb:<vendor>:<product>:<serial>` ambiguous.
inline bool usable_serial(const std::string& serial) noexcept
{
    return !serial.empty() && serial.size() <= longest_serial
        && std::ranges::all_of(serial, [](const char each) { return each >= first_printable && each <= last_printable && each != ':'; });
}

/// @brief Reads where the device is plugged in and the serial number it states.
/// @param usb The `usb` member of the capabilities.
/// @param capabilities Receives what is read; a member that is not well formed is left out.
inline void placement_of(const Json& usb, BridgeCapabilities& capabilities)
{
    // A null member is unknown; a malformed one is refused.
    const auto stated = [&usb](const char* key) { const auto found = usb.find(key); return found != usb.end() && !found->is_null(); };
    if (const auto bus = usb.find("bus"); stated("bus")) {
        capabilities.bus = byte_of(*bus);
        capabilities.placement_refused |= !capabilities.bus;
    }
    if (const auto ports = usb.find("port_path"); stated("port_path")) {
        bool whole = ports->is_array() && ports->size() <= deepest_port_path;
        for (const Json& port : *ports) {
            const auto number = whole ? byte_of(port) : std::nullopt;
            whole = whole && number;
            if (whole) { capabilities.port_path.push_back(*number); }
        }
        if (!whole) { capabilities.port_path.clear(); }
        capabilities.placement_refused |= !whole;
    }
    if (const auto serial = usb.find("serial"); stated("serial")) {
        const bool whole = serial->is_string() && usable_serial(serial->get_ref<const std::string&>());
        if (whole) { capabilities.serial = serial->get<std::string>(); }
        capabilities.placement_refused |= !whole;
    }
}

/// @brief Reads what the frontend says of itself.
/// @param message Message from the bridge.
/// @return The capabilities; nothing when not told.
inline std::optional<BridgeCapabilities> capabilities_of(const Json& message)
{
    const auto found = message.find("capabilities");
    if (found == message.end() || !found->is_object()) { return std::nullopt; }
    BridgeCapabilities capabilities;
    if (const auto usb = found->find("usb"); usb != found->end() && usb->is_object()) {
        capabilities.vendor_id = identifier_of(*usb, "vendor");
        capabilities.product_id = identifier_of(*usb, "product");
        placement_of(*usb, capabilities);
    }
    if (const auto driver = found->find("driver"); driver != found->end() && driver->is_string()) {
        capabilities.driver = driver->get<std::string>();
    }
    capabilities.frequency_hertz = range_of(*found, "frequency_hz");
    capabilities.symbol_rate = range_of(*found, "symbol_rate");
    capabilities.multiple_plp = flag_of(*found, "multiple_plp");
    capabilities.fec_auto = flag_of(*found, "fec_auto");
    return capabilities;
}

/// @brief Reads the tuner as the bridge describes it.
/// @param message Message from the bridge.
/// @return The description; nothing when the name or the systems are missing.
inline std::optional<BridgeDescription> described(const Json& message)
{
    const auto name = message.find("name");
    const auto systems = message.find("delivery_systems");
    if (name == message.end() || !name->is_string() || systems == message.end() || !systems->is_array()) {
        return std::nullopt;
    }
    return BridgeDescription{name->get<std::string>(), systems_of(*systems), capabilities_of(message)};
}

} // namespace qvn::adapters::usbhost
