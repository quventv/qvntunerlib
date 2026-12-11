#include "application/device_selection.hpp"

#include <algorithm>
#include <utility>

#include "domain/multiplex.hpp"

namespace qvn::application {

namespace {

/// @brief Names the delivery system a multiplex is received with.
class SystemOf final : public domain::MultiplexVisitor<DeliverySystem> {
public:
    DeliverySystem visit(const domain::TerrestrialMultiplex& multiplex) override
    {
        return multiplex.generation() == domain::TerrestrialGeneration::second ? DeliverySystem::dvb_t2 : DeliverySystem::dvb_t;
    }

    DeliverySystem visit(const domain::CableMultiplex&) override { return DeliverySystem::dvb_c; }

    DeliverySystem visit(const domain::SatelliteMultiplex& multiplex) override
    {
        return multiplex.generation() == domain::SatelliteGeneration::second ? DeliverySystem::dvb_s2 : DeliverySystem::dvb_s;
    }

    DeliverySystem visit(const domain::AtscMultiplex&) override { return DeliverySystem::atsc; }
};

/// @brief Lists the systems a device receives, less those its quirk says it cannot tune.
/// @param device The device.
/// @param quirks The quirks of the known devices, or null.
/// @return The systems of the device that this library names.
std::vector<DeliverySystem> received_by(const TunerDevice& device, const DeviceQuirkTable* quirks)
{
    std::vector<DeliverySystem> systems;
    systems.reserve(device.systems.size());
    for (const auto& name : device.systems) {
        if (const auto system = delivery_system_named(name)) { systems.push_back(*system); }
    }
    if (quirks != nullptr) {
        if (const auto quirk = quirks->find(device.vendor_id, device.product_id)) {
            std::erase_if(systems, [&quirk](DeliverySystem each) { return std::ranges::contains(quirk->unusable, each); });
        }
    }
    return systems;
}

/// @brief Joins the names of systems with commas.
/// @param systems The systems.
/// @return The names, or `none` when there is no system.
std::string named(std::span<const DeliverySystem> systems)
{
    if (systems.empty()) { return "none"; }
    std::string text;
    for (const auto system : systems) {
        if (!text.empty()) { text += ", "; }
        text += code_of(system);
    }
    return text;
}

} // namespace

std::vector<DeliverySystem> PlanSystems::of(const CarrierPlan& plan) const
{
    std::vector<DeliverySystem> systems;
    SystemOf system_of;
    for (const auto& carrier : plan.carriers()) {
        const auto system = carrier->accept(system_of);
        if (!std::ranges::contains(systems, system)) { systems.push_back(system); }
    }
    return systems;
}

std::expected<std::size_t, DeviceRefusal> DeviceSelection::choose(std::span<const TunerDevice> devices, std::span<const DeliverySystem> needed,
    const DeviceQuirkTable* quirks) const
{
    for (std::size_t at = 0; at < devices.size(); ++at) {
        if (receives(devices[at], needed, quirks)) { return at; }
    }
    return std::unexpected(DeviceRefusal{std::vector<DeliverySystem>(needed.begin(), needed.end()), std::vector<TunerDevice>(devices.begin(), devices.end())});
}

bool DeviceSelection::receives(const TunerDevice& device, std::span<const DeliverySystem> needed, const DeviceQuirkTable* quirks) const
{
    if (device.systems.empty()) { return true; }
    const auto received = received_by(device, quirks);
    return std::ranges::any_of(needed, [&received](DeliverySystem each) { return std::ranges::contains(received, each); });
}

std::string DeviceSelection::describe_mismatch(const TunerDevice& device, std::span<const DeliverySystem> needed, const DeviceQuirkTable* quirks) const
{
    return "The tuner '" + device.name + "' receives " + named(received_by(device, quirks)) + ", and the plan asks for " + named(needed) +
        "; no carrier can be tried on it. Leave out --device to let the host choose.";
}

std::string DeviceSelection::describe(const DeviceRefusal& refusal) const
{
    return describe(refusal, nullptr);
}

std::string DeviceSelection::describe(const DeviceRefusal& refusal, const DeviceQuirkTable* quirks) const
{
    std::string text = "No tuner receives what the plan asks for (" + named(refusal.needed) + "); the tuners found are ";
    if (refusal.found.empty()) { text += "none"; }
    for (std::size_t at = 0; at < refusal.found.size(); ++at) {
        if (at != 0) { text += ", "; }
        text += "'" + refusal.found[at].name + "' (" + named(received_by(refusal.found[at], quirks)) + ")";
    }
    return text + "; name a tuner with --device.";
}

} // namespace qvn::application
