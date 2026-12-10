#pragma once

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

} // namespace qvn::application
