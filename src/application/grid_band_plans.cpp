#include "application/grid_band_plans.hpp"

#include <memory>
#include <optional>

namespace qvn::application {

std::vector<CarrierAlternatives> TerrestrialGridPlan::groups() const
{
    std::vector<CarrierAlternatives> groups;
    groups.reserve(grid_.channels().size());
    for (const auto& channel : grid_.channels()) {
        groups.emplace_back(
            std::make_shared<domain::TerrestrialMultiplex>(channel.frequency, channel.width_hertz, std::nullopt),
            std::vector<std::shared_ptr<const domain::Multiplex>>{std::make_shared<domain::TerrestrialMultiplex>(
                channel.frequency, channel.width_hertz, std::nullopt, domain::TerrestrialGeneration::second)});
    }
    return groups;
}

std::vector<CarrierAlternatives> AtscGridPlan::groups() const
{
    std::vector<CarrierAlternatives> groups;
    groups.reserve(grid_.channels().size());
    for (const auto& channel : grid_.channels()) {
        groups.emplace_back(std::make_shared<domain::AtscMultiplex>(channel.frequency));
    }
    return groups;
}

} // namespace qvn::application
