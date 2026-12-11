#include "host/device_choice.hpp"

#include <string_view>
#include <utility>

#include "application/device_selection.hpp"
#include "domain/contract.hpp"

namespace qvn::host {

namespace {

/// @brief The backend whose source names a tuner among those the machine lists.
constexpr std::string_view tsduck_backend = "tsduck";

} // namespace

std::expected<DeviceChoice::Chosen, std::string> DeviceChoice::of(const HostOptions& options, const InventoryMaker& inventory) const
{
    QVN_EXPECTS(options.carrier_plan != nullptr);
    if (options.device_named || options.backend != tsduck_backend) { return Chosen{options.device, {}}; }
    const auto tuners = inventory();
    if (!tuners) { return Chosen{options.device, "The tuners of the backend could not be listed; " + options.device + " is used."}; }
    const auto listed = tuners->list();
    if (!listed) {
        return Chosen{options.device, "The tuners could not be listed (" + std::string(application::code_of(listed.error())) + "); " + options.device + " is used."};
    }
    if (listed->empty()) { return Chosen{options.device, "No tuner was listed; " + options.device + " is used."}; }
    const application::DeviceSelection selection;
    const auto chosen = selection.choose(*listed, application::PlanSystems().of(*options.carrier_plan), options.quirks.get());
    if (!chosen) { return std::unexpected(selection.describe(chosen.error())); }
    if (*chosen == 0) { return Chosen{options.device, {}}; }
    const auto& name = (*listed)[*chosen].name;
    return Chosen{name, "The first tuner does not receive what the plan asks for; '" + name + "' does."};
}

} // namespace qvn::host
