#include "application/european_band_plan.hpp"

#include <stdexcept>

#include "application/band_plan_registry.hpp"

namespace qvn::application {

EuropeanBandPlan::EuropeanBandPlan()
{
    auto plan = BandPlanRegistry::embedded().make("europe");
    if (!plan) { throw std::logic_error("The compiled band plan table has no europe entry"); }
    plan_ = std::move(*plan);
}

std::vector<CarrierAlternatives> EuropeanBandPlan::groups() const
{
    return plan_->groups();
}

} // namespace qvn::application
