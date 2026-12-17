#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <utility>
#include <vector>

#include "application/carrier_plan.hpp"
#include "application/channel_grid.hpp"

namespace qvn::application {

/// @brief Offers each channel of a grid as a DVB-T carrier, with its DVB-T2 form as the fallback.
class TerrestrialGridPlan final : public CarrierPlan {
public:
    /// @brief Makes a plan over a grid.
    /// @param grid The channels to ask.
    explicit TerrestrialGridPlan(ChannelGrid grid) noexcept : grid_(std::move(grid)) {}

    /// @inheritdoc
    [[nodiscard]] std::vector<CarrierAlternatives> groups() const override;

private:
    ChannelGrid grid_;
};

/// @brief Offers each channel of a grid as an ATSC carrier; the width only places the next channel.
class AtscGridPlan final : public CarrierPlan {
public:
    /// @brief Makes a plan over a grid.
    /// @param grid The channels to ask.
    explicit AtscGridPlan(ChannelGrid grid) noexcept : grid_(std::move(grid)) {}

    /// @inheritdoc
    [[nodiscard]] std::vector<CarrierAlternatives> groups() const override;

private:
    ChannelGrid grid_;
};

/// @brief Offers each channel of a grid as a DVB-C carrier at each listed symbol rate, in the order listed.
/// @details The modulation is left to the tuner.
class CableGridPlan final : public CarrierPlan {
public:
    /// @brief The most symbol rates a plan lists.
    static constexpr std::size_t max_symbol_rates = 8;

    /// @brief Makes a plan over a grid.
    /// @param grid The channels to ask.
    /// @param symbol_rates The rates to try on each channel, in symbols per second, most likely first.
    /// @pre The grid holds a channel, which `ChannelGrid::make` always ensures.
    /// @return The plan, or `BandPlanError::range` when no rate is listed, more than `max_symbol_rates` are, a rate is
    /// zero, repeated, or not below the width of every channel.
    [[nodiscard]] static std::expected<CableGridPlan, BandPlanError> make(ChannelGrid grid, std::vector<std::uint32_t> symbol_rates);

    /// @inheritdoc
    [[nodiscard]] std::vector<CarrierAlternatives> groups() const override;

private:
    /// @brief Holds a grid and rates already checked.
    /// @param grid The channels to ask.
    /// @param symbol_rates The rates to try on each channel.
    CableGridPlan(ChannelGrid grid, std::vector<std::uint32_t> symbol_rates) noexcept
        : grid_(std::move(grid)), symbol_rates_(std::move(symbol_rates))
    {
    }

    ChannelGrid grid_;
    std::vector<std::uint32_t> symbol_rates_;
};

} // namespace qvn::application
