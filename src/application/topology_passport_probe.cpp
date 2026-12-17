#include "application/topology_passport_probe.hpp"

#include <algorithm>
#include <array>
#include <string_view>
#include <utility>

namespace qvn::application {

namespace {

/// @brief The site of the lines of the probe.
constexpr std::string_view site = "passport.topology";

/// @brief The statistics the standard BDA interface defines, read as percentages of a scale the driver does not state.
constexpr std::array<MeasureKind, 2> standard_statistics{MeasureKind::strength, MeasureKind::quality};

/// @brief Gets how a step ended for a fact the topology states or leaves out.
/// @param stated Whether the topology states the fact.
/// @return `ok` when it does, `unsupported` when it does not.
ProbeResult result_of(bool stated) noexcept
{
    return stated ? ProbeResult::ok : ProbeResult::unsupported;
}

/// @brief Adds the delivery systems the inventory lists, and a notice for each name this library has no system for.
/// @param passport The passport that receives them.
/// @param device The device, as the inventory lists it.
void add_systems(DevicePassport& passport, const TunerDevice& device)
{
    for (const auto& name : device.systems) {
        const auto system = delivery_system_named(name);
        if (!system.has_value()) {
            if (!std::ranges::contains(passport.notices, PassportNotice::unknown_delivery_system)) {
                passport.notices.push_back(PassportNotice::unknown_delivery_system);
            }
            continue;
        }
        if (std::ranges::any_of(passport.systems, [&](const ReceptionSystem& each) { return each.system == *system; })) { continue; }
        passport.systems.push_back(ReceptionSystem{.system = *system, .frequency_hertz = std::nullopt, .symbol_rate = std::nullopt,
            .bandwidths_hertz = {}, .modulations = {}, .features = {}});
    }
}

/// @brief Names the driver, leaving a text the platform did not read as nothing.
/// @param facts What the platform read.
/// @return The driver.
DriverIdentity driver_of(const DeviceTopologyFacts& facts)
{
    DriverIdentity driver;
    if (!facts.driver_name.empty()) { driver.name = DeviceText(facts.driver_name); }
    if (!facts.driver_version.empty()) { driver.version = DeviceText(facts.driver_version); }
    return driver;
}

} // namespace

std::expected<DevicePassport, TunerError> TopologyPassportProbe::probe(const TunerDevice& device, std::size_t ordinal) const
{
    const auto read = reading_.read(ordinal);
    if (!read.has_value()) {
        diagnostics_.warning(site, "The topology of tuner {} could not be read: {}.", ordinal, code_of(read.error()));
        return std::unexpected(read.error());
    }
    const DeviceTopologyFacts& facts = *read;
    DevicePassport passport{.platform = PassportPlatform::windows,
        .device = {.ordinal = ordinal, .vendor_id = facts.vendor_id ? facts.vendor_id : device.vendor_id,
            .product_id = facts.product_id ? facts.product_id : device.product_id, .model = DeviceText(device.name), .driver = driver_of(facts)},
        .systems = {}, .measures = {}, .tuner_group = std::nullopt, .steps = {}, .notices = {}, .trial = std::nullopt};
    if (facts.tuner_group != 0) { passport.tuner_group = facts.tuner_group; }
    add_systems(passport, device);
    if (facts.signal_statistics) {
        for (const auto kind : standard_statistics) {
            passport.measures.push_back(Measure{kind, MeasureUnit::percent, MeasureScale::uncalibrated, MeasureSource::bda_standard});
        }
    }
    const bool driver_read = !facts.driver_name.empty() || !facts.driver_version.empty();
    passport.steps = {{ProbeStepKind::open, ProbeResult::skipped, std::nullopt},
        {ProbeStepKind::delivery_systems, result_of(!passport.systems.empty()), std::nullopt},
        {ProbeStepKind::statistics, result_of(facts.signal_statistics), std::nullopt},
        {ProbeStepKind::topology, ProbeResult::ok, std::nullopt},
        {ProbeStepKind::driver, result_of(driver_read), std::nullopt},
        {ProbeStepKind::vendor_registry, result_of(facts.vendor_extension), std::nullopt}};
    if (!driver_read) { diagnostics_.debug(site, "The platform gave no driver text for tuner {}.", ordinal); }
    diagnostics_.info(site, "Probed tuner {}: {} systems, {} measures.", ordinal, passport.systems.size(), passport.measures.size());
    return passport;
}

} // namespace qvn::application