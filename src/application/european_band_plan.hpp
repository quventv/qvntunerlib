#pragma once

#include <memory>

#include "application/carrier_plan.hpp"

namespace qvn::application {

/// @brief Provides the current European terrestrial VHF III and UHF broadcast channels.
/// @details Delegates to the `europe` entry of the compiled band plan table. It stays for the callers that exist;
/// a caller that selects a plan by name uses `BandPlanRegistry`.
class EuropeanBandPlan final : public CarrierPlan {
public:
    /// @brief Makes the plan from the compiled table entry `europe`.
    /// @exception std::logic_error The compiled table is invalid.
    EuropeanBandPlan();

    /// @brief Gets VHF 5–12 at 7 MHz, then UHF 21–48 at 8 MHz, DVB-T before DVB-T2.
    [[nodiscard]] std::vector<CarrierAlternatives> groups() const override;

private:
    std::shared_ptr<const CarrierPlan> plan_;
};

} // namespace qvn::application
