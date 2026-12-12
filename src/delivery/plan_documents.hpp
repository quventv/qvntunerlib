#pragma once

#include <chrono>
#include <span>
#include <string>

#include "application/band_plan_registry.hpp"

namespace qvn::delivery {

/// @brief Writes the plans of the plan table as JSON for the native interface.
class PlanDocuments final {
public:
    /// @brief Writes the plans.
    /// @param plans The summaries, in table order.
    /// @param lock_wait The longest wait for a tuner to lock, which the estimate is made from.
    /// @return A JSON array of `{"name","title","countries","systems","carriers","estimatedSeconds"}`.
    [[nodiscard]] std::string list(std::span<const application::PlanSummary> plans, std::chrono::milliseconds lock_wait) const;
};

} // namespace qvn::delivery
