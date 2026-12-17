#pragma once

#include <optional>

#include "application/band_plan_registry.hpp"
#include "application/scan_control.hpp"

namespace qvn::delivery {

/// @brief Groups the roles the native interface needs to run scans.
/// @details A desk always starts and describes the scan of the configured plan. It starts the scan of a plan a request
/// names only when it was made with the roles that choice needs.
class ScanDesk final {
public:
    /// @brief Holds the roles a request that names a plan needs.
    struct PlanChoice {
        /// @brief Starts a scan of the plan chosen.
        application::ScanPlanControl& control;
        /// @brief Gives each plan by its name.
        const application::BandPlanRegistry& registry;
    };

    /// @brief Makes a desk that scans only the plan the device is configured with.
    /// @param control The scans started and described; it must outlive the desk.
    /// @details The constructor is not explicit: a control that cannot choose a plan is a desk already, and a call
    /// site without plan choice passes the control as it did before the desk existed.
    ScanDesk(application::ScanControl& control) noexcept : control_(control) {}

    /// @brief Makes a desk that can also scan a plan a request names.
    /// @param control The scans started and described; it must outlive the desk.
    /// @param plans Starts the scan of a chosen plan; it must outlive the desk.
    /// @param registry The plans a request may name; it must outlive the desk.
    ScanDesk(application::ScanControl& control, application::ScanPlanControl& plans, const application::BandPlanRegistry& registry) noexcept
        : control_(control), choice_(PlanChoice{plans, registry})
    {
    }

    /// @brief Gets the control of the configured scan.
    /// @return The control.
    [[nodiscard]] application::ScanControl& control() const noexcept { return control_; }

    /// @brief Gets the roles that start a chosen plan.
    /// @return The roles, or nothing when this desk scans only the configured plan.
    [[nodiscard]] const std::optional<PlanChoice>& choice() const noexcept { return choice_; }

private:
    /// @brief The scans started and described.
    application::ScanControl& control_;
    /// @brief The roles that choose a plan, or nothing.
    std::optional<PlanChoice> choice_;
};

} // namespace qvn::delivery
