#include "application/device_selection.hpp"

#include <algorithm>
#include <utility>

#include "domain/multiplex.hpp"

namespace qvn::application {

namespace {

/// @brief Names the delivery system a multiplex is received with.
class SystemOf final : public domain::MultiplexVisitor<DeliverySystem> {
public:
    /// @inheritdoc
    DeliverySystem visit(const domain::TerrestrialMultiplex& multiplex) override
    {
        return multiplex.generation() == domain::TerrestrialGeneration::second ? DeliverySystem::dvb_t2 : DeliverySystem::dvb_t;
    }

    /// @inheritdoc
    DeliverySystem visit(const domain::CableMultiplex&) override { return DeliverySystem::dvb_c; }

    /// @inheritdoc
    DeliverySystem visit(const domain::SatelliteMultiplex& multiplex) override
    {
        return multiplex.generation() == domain::SatelliteGeneration::second ? DeliverySystem::dvb_s2 : DeliverySystem::dvb_s;
    }

    /// @inheritdoc
    DeliverySystem visit(const domain::AtscMultiplex&) override { return DeliverySystem::atsc; }
};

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
    const auto systems = received(device, quirks);
    return std::ranges::any_of(needed, [&systems](DeliverySystem each) { return std::ranges::contains(systems, each); });
}

std::vector<DeliverySystem> DeviceSelection::received(const TunerDevice& device, const DeviceQuirkTable* quirks) const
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

} // namespace qvn::application
