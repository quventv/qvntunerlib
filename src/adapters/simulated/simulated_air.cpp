#include "adapters/simulated/simulated_air.hpp"

#include <algorithm>
#include <set>
#include <utility>

namespace qvn::adapters {

namespace {

using application::DeliverySystem;
using application::ReceptionSystem;
using application::TunerError;

/// @brief What a multiplex asks of a device.
struct Needs {
    /// @brief The delivery system.
    DeliverySystem system;
    /// @brief The channel width, for a terrestrial multiplex.
    std::optional<std::uint32_t> bandwidth_hertz;
    /// @brief The symbol rate, for a cable or satellite multiplex.
    std::optional<std::uint32_t> symbol_rate;
    /// @brief Whether the multiplex names a physical layer pipe.
    bool plp;
};

/// @brief Reads what each kind of multiplex asks of a device.
class NeedsOf final : public domain::MultiplexVisitor<Needs> {
public:
    /// @inheritdoc
    Needs visit(const domain::TerrestrialMultiplex& multiplex) override
    {
        const bool second = multiplex.generation() == domain::TerrestrialGeneration::second;
        return {second ? DeliverySystem::dvb_t2 : DeliverySystem::dvb_t, multiplex.bandwidth_hertz(), std::nullopt, multiplex.plp().has_value()};
    }

    /// @inheritdoc
    Needs visit(const domain::CableMultiplex& multiplex) override { return {DeliverySystem::dvb_c, std::nullopt, multiplex.symbol_rate(), false}; }

    /// @inheritdoc
    Needs visit(const domain::SatelliteMultiplex& multiplex) override
    {
        const bool second = multiplex.generation() == domain::SatelliteGeneration::second;
        return {second ? DeliverySystem::dvb_s2 : DeliverySystem::dvb_s, std::nullopt, multiplex.symbol_rate(), false};
    }

    /// @inheritdoc
    Needs visit(const domain::AtscMultiplex&) override { return {DeliverySystem::atsc, std::nullopt, std::nullopt, false}; }
};

/// @brief Tells whether a value lies in a range.
/// @param range The range, or nothing for a quantity the device states no range of.
/// @param value The value.
/// @return True when there is no range or the value is inside it, ends included.
bool within(const std::optional<application::ValueRange>& range, std::uint64_t value) noexcept
{
    return !range.has_value() || (value >= range->min && value <= range->max);
}

/// @brief Tells whether a system of a passport holds a multiplex in its frequency, symbol rate and width.
/// @param system The system.
/// @param multiplex The multiplex.
/// @param needs What the multiplex asks.
/// @return True when each quantity the multiplex states is within what the system states.
bool lists(const ReceptionSystem& system, const domain::Multiplex& multiplex, const Needs& needs)
{
    if (!within(system.frequency_hertz, multiplex.frequency().hertz())) { return false; }
    if (needs.symbol_rate.has_value() && !within(system.symbol_rate, *needs.symbol_rate)) { return false; }
    return !needs.bandwidth_hertz.has_value() || system.bandwidths_hertz.empty() || std::ranges::contains(system.bandwidths_hertz, *needs.bandwidth_hertz);
}

/// @brief Finds the system of a passport a multiplex needs, with its ranges.
/// @param passport The passport.
/// @param multiplex The multiplex.
/// @param needs What the multiplex asks.
/// @return The system, or `failed` when the passport does not list it or its ranges do not hold the multiplex.
std::expected<const ReceptionSystem*, TunerError> supported_system(const application::DevicePassport& passport, const domain::Multiplex& multiplex,
    const Needs& needs)
{
    const auto system = std::ranges::find_if(passport.systems, [&](const ReceptionSystem& each) { return each.system == needs.system; });
    if (system == passport.systems.end() || !lists(*system, multiplex, needs)) { return std::unexpected(TunerError::failed); }
    return &*system;
}

/// @brief Checks that a device that is asked for a PLP can select one.
/// @param system The system of the device.
/// @param needs What the multiplex asks.
/// @return Nothing, or `plp_unsupported` when a PLP is asked of a device whose feature is false or was not read.
std::expected<void, TunerError> check_pipes(const ReceptionSystem& system, const Needs& needs)
{
    if (needs.plp && !system.features.multiple_plp.value_or(false)) { return std::unexpected(TunerError::plp_unsupported); }
    return {};
}

} // namespace

std::expected<std::shared_ptr<SimulatedAir>, SimulationFault> SimulatedAir::make(std::vector<application::DevicePassport> devices,
    std::vector<SimulatedCarrier> carriers, SimulatedRules rules)
{
    std::set<std::uint64_t> seen;
    for (const auto& carrier : carriers) {
        if (!seen.insert(carrier.frequency_hertz).second) { return std::unexpected(SimulationFault::duplicate_carrier); }
    }
    return std::shared_ptr<SimulatedAir>(new SimulatedAir(std::move(devices), std::move(carriers), rules));
}

SimulatedAir::SimulatedAir(std::vector<application::DevicePassport> devices, std::vector<SimulatedCarrier> carriers, SimulatedRules rules)
    : devices_(std::move(devices)), carriers_(std::move(carriers)), rules_(rules)
{
}

HolderId SimulatedAir::issue_holder() noexcept
{
    const std::scoped_lock lock(mutex_);
    return HolderId(next_holder_++);
}

std::expected<const SimulatedCarrier*, TunerError> SimulatedAir::tune(std::size_t index, HolderId holder, const domain::Multiplex& multiplex)
{
    if (index >= devices_.size()) { return std::unexpected(TunerError::gone); }
    NeedsOf visitor;
    const Needs needs = multiplex.accept(visitor);
    const std::scoped_lock lock(mutex_);
    release_locked(index, holder);
    const auto system = supported_system(devices_[index], multiplex, needs);
    if (!system) { return std::unexpected(system.error()); }
    if (const auto pipes = check_pipes(**system, needs); !pipes) { return std::unexpected(pipes.error()); }
    const std::uint64_t frequency = multiplex.frequency().hertz();
    if (const auto group = check_group(index, frequency); !group) { return std::unexpected(group.error()); }
    const auto carrier = carrier_at(frequency);
    if (!carrier) { return carrier; }
    held_.insert_or_assign(index, Hold{frequency, holder});
    return carrier;
}

void SimulatedAir::release(std::size_t index, HolderId holder) noexcept
{
    const std::scoped_lock lock(mutex_);
    release_locked(index, holder);
}

void SimulatedAir::release_locked(std::size_t index, HolderId holder) noexcept
{
    if (const auto held = held_.find(index); held != held_.end() && held->second.holder == holder) { held_.erase(held); }
}

std::expected<void, TunerError> SimulatedAir::check_group(std::size_t index, std::uint64_t frequency) const
{
    const auto& group = devices_[index].tuner_group;
    if (rules_.groups != TunerGroups::exclusive || !group.has_value()) { return {}; }
    const bool conflict = std::ranges::any_of(held_, [&](const auto& each) {
        return each.first != index && devices_[each.first].tuner_group == group && each.second.frequency_hertz != frequency;
    });
    if (conflict) { return std::unexpected(TunerError::busy); }
    return {};
}

std::expected<const SimulatedCarrier*, TunerError> SimulatedAir::carrier_at(std::uint64_t frequency) const
{
    const auto carrier = std::ranges::find_if(carriers_, [frequency](const SimulatedCarrier& each) { return each.frequency_hertz == frequency; });
    if (carrier == carriers_.end()) { return std::unexpected(TunerError::no_signal); }
    return &*carrier;
}

} // namespace qvn::adapters