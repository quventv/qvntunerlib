#pragma once

#include <string_view>
#include <vector>

#include "application/band_plan_registry.hpp"

namespace qvn::testing {

/// @brief Gives the carrier groups of a plan of the table compiled into the library.
class EmbeddedPlans final {
public:
    /// @brief Gets the groups of a plan.
    /// @param name The plan, as the compiled table names it.
    /// @return The groups in the order a scan asks them.
    /// @exception std::logic_error The compiled table is invalid.
    /// @exception std::bad_expected_access The table has no plan of this name.
    [[nodiscard]] std::vector<application::CarrierAlternatives> groups(std::string_view name) const
    {
        return application::BandPlanRegistry::embedded().make(name).value()->groups();
    }
};

} // namespace qvn::testing