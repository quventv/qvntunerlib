#include "application/grid_band_plans.hpp"

#include <algorithm>
#include <cstddef>
#include <memory>
#include <optional>
#include <ranges>
#include <span>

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

std::expected<CableGridPlan, BandPlanError> CableGridPlan::make(ChannelGrid grid, std::vector<std::uint32_t> symbol_rates)
{
    if (symbol_rates.empty() || symbol_rates.size() > max_symbol_rates) { return std::unexpected(BandPlanError::range); }
    const auto narrowest = std::ranges::min(grid.channels() | std::views::transform(&GridChannel::width_hertz));
    for (std::size_t at = 0; at < symbol_rates.size(); ++at) {
        const bool repeated = std::ranges::find(symbol_rates.begin(), symbol_rates.begin() + static_cast<std::ptrdiff_t>(at), symbol_rates[at]) !=
                              symbol_rates.begin() + static_cast<std::ptrdiff_t>(at);
        if (symbol_rates[at] == 0 || symbol_rates[at] >= narrowest || repeated) { return std::unexpected(BandPlanError::range); }
    }
    return CableGridPlan(std::move(grid), std::move(symbol_rates));
}

std::vector<CarrierAlternatives> CableGridPlan::groups() const
{
    std::vector<CarrierAlternatives> groups;
    groups.reserve(grid_.channels().size());
    for (const auto& channel : grid_.channels()) {
        std::vector<std::shared_ptr<const domain::Multiplex>> rest;
        for (const auto rate : std::span(symbol_rates_).subspan(1)) {
            rest.push_back(std::make_shared<domain::CableMultiplex>(channel.frequency, rate));
        }
        groups.emplace_back(std::make_shared<domain::CableMultiplex>(channel.frequency, symbol_rates_.front()), std::move(rest));
    }
    return groups;
}

} // namespace qvn::application
