#include "adapters/simulated/simulated_air.hpp"

#include <algorithm>
#include <set>
#include <stdexcept>
#include <utility>

namespace qvn::adapters {

namespace {

using application::DeliverySystem;
using application::ReceptionSystem;
using application::TunerError;

/// @brief What a multiplex asks of a device.
struct Needs {
    DeliverySystem system;
    std::optional<std::uint32_t> bandwidth_hertz;
    std::optional<std::uint32_t> symbol_rate;
    bool plp;
};

class NeedsOf final : public domain::MultiplexVisitor<Needs> {
public:
    Needs visit(const domain::TerrestrialMultiplex& multiplex) override
    {
        const bool second = multiplex.generation() == domain::TerrestrialGeneration::second;
        return {second ? DeliverySystem::dvb_t2 : DeliverySystem::dvb_t, multiplex.bandwidth_hertz(), std::nullopt, multiplex.plp().has_value()};
    }

    Needs visit(const domain::CableMultiplex& multiplex) override { return {DeliverySystem::dvb_c, std::nullopt, multiplex.symbol_rate(), false}; }

    Needs visit(const domain::SatelliteMultiplex& multiplex) override
    {
        const bool second = multiplex.generation() == domain::SatelliteGeneration::second;
        return {second ? DeliverySystem::dvb_s2 : DeliverySystem::dvb_s, std::nullopt, multiplex.symbol_rate(), false};
    }

    Needs visit(const domain::AtscMultiplex&) override { return {DeliverySystem::atsc, std::nullopt, std::nullopt, false}; }
};

bool within(const std::optional<application::ValueRange>& range, std::uint64_t value) noexcept
{
    return !range.has_value() || (value >= range->min && value <= range->max);
}

bool lists(const ReceptionSystem& system, const domain::Multiplex& multiplex, const Needs& needs)
{
    if (!within(system.frequency_hertz, multiplex.frequency().hertz())) { return false; }
    if (needs.symbol_rate.has_value() && !within(system.symbol_rate, *needs.symbol_rate)) { return false; }
    return !needs.bandwidth_hertz.has_value() || system.bandwidths_hertz.empty() || std::ranges::contains(system.bandwidths_hertz, *needs.bandwidth_hertz);
}

} // namespace

SimulatedAir::SimulatedAir(std::vector<application::DevicePassport> devices, std::vector<SimulatedCarrier> carriers, SimulatedRules rules)
    : devices_(std::move(devices)), carriers_(std::move(carriers)), rules_(rules)
{
    std::set<std::uint64_t> seen;
    for (const auto& carrier : carriers_) {
        if (!seen.insert(carrier.frequency_hertz).second) { throw std::invalid_argument("simulated carriers"); }
    }
}

const application::DevicePassport& SimulatedAir::passport(std::size_t index) const
{
    return devices_.at(index);
}

std::expected<const SimulatedCarrier*, TunerError> SimulatedAir::tune(std::size_t index, const void* holder, const domain::Multiplex& multiplex)
{
    if (index >= devices_.size()) { return std::unexpected(TunerError::gone); }
    NeedsOf visitor;
    const Needs needs = multiplex.accept(visitor);
    const auto& passport = devices_[index];
    const std::scoped_lock lock(mutex_);
    // A refusal frees the asking holder; another holder keeps its hold.
    if (const auto held = held_.find(index); held != held_.end() && held->second.holder == holder) { held_.erase(held); }
    const auto system = std::ranges::find_if(passport.systems, [&](const ReceptionSystem& each) { return each.system == needs.system; });
    if (system == passport.systems.end() || !lists(*system, multiplex, needs)) { return std::unexpected(TunerError::failed); }
    if (needs.plp && !system->features.multiple_plp.value_or(false)) { return std::unexpected(TunerError::plp_unsupported); }
    const std::uint64_t frequency = multiplex.frequency().hertz();
    if (rules_.groups == TunerGroups::exclusive && passport.tuner_group.has_value()) {
        for (const auto& [other, held] : held_) {
            if (other != index && devices_[other].tuner_group == passport.tuner_group && held.frequency_hertz != frequency) { return std::unexpected(TunerError::busy); }
        }
    }
    const auto carrier = std::ranges::find_if(carriers_, [frequency](const SimulatedCarrier& each) { return each.frequency_hertz == frequency; });
    if (carrier == carriers_.end()) { return std::unexpected(TunerError::no_signal); }
    held_[index] = Hold{frequency, holder};
    return &*carrier;
}

void SimulatedAir::release(std::size_t index, const void* holder) noexcept
{
    const std::scoped_lock lock(mutex_);
    if (const auto held = held_.find(index); held != held_.end() && held->second.holder == holder) { held_.erase(held); }
}

} // namespace qvn::adapters