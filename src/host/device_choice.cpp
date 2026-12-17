#include "host/device_choice.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

#include "application/device_selection.hpp"
#include "application/device_source.hpp"
#include "domain/contract.hpp"

namespace qvn::host {

namespace {

/// @brief The backend whose source names a tuner among those the machine lists.
constexpr std::string_view tsduck_backend = "tsduck";

/// @brief Finds the listed tuner a source names.
/// @param devices The listed tuners.
/// @param source A name as the inventory writes it, or a position as `:<n>`.
/// @return The tuner, or null when the source names none.
const application::TunerDevice* named_in(std::span<const application::TunerDevice> devices, std::string_view source)
{
    if (source.empty()) { return nullptr; }
    const auto position = application::DeviceSource::position_in(devices, source);
    return position ? &devices[*position] : nullptr;
}

/// @brief Joins the names of delivery systems with commas, or says `none`.
/// @param systems The systems.
/// @return The text.
std::string listed_systems(std::span<const application::DeliverySystem> systems)
{
    if (systems.empty()) { return "none"; }
    std::string text;
    for (const auto system : systems) {
        if (!text.empty()) { text += ", "; }
        text += application::code_of(system);
    }
    return text;
}

/// @brief Says that a tuner the person named receives nothing the plan asks for.
/// @param device The tuner.
/// @param needed The systems the plan asks for.
/// @param quirks What is known of the tuners, or null.
/// @return The sentence.
std::string mismatch_of(const application::TunerDevice& device, std::span<const application::DeliverySystem> needed,
    const application::DeviceQuirkTable* quirks)
{
    return "The tuner '" + device.name + "' receives " + listed_systems(application::DeviceSelection().received(device, quirks)) +
        ", and the plan asks for " + listed_systems(needed) + "; no carrier can be tried on it. Leave out --device to let the host choose.";
}

/// @brief Says that no listed tuner receives what the plan asks for, naming each with what it receives.
/// @param refusal The refusal of the selection.
/// @param quirks What is known of the tuners, or null.
/// @return The sentence.
std::string refusal_of(const application::DeviceRefusal& refusal, const application::DeviceQuirkTable* quirks)
{
    std::string text = "No tuner receives what the plan asks for (" + listed_systems(refusal.needed) + "); the tuners found are ";
    for (std::size_t at = 0; at < refusal.found.size(); ++at) {
        if (at != 0) { text += ", "; }
        text += "'" + refusal.found[at].name + "' (" + listed_systems(application::DeviceSelection().received(refusal.found[at], quirks)) + ")";
    }
    return text + "; name a tuner with --device.";
}

} // namespace

std::expected<DeviceChoice::Chosen, std::string> DeviceChoice::of(const HostOptions& options, const InventoryMaker& inventory) const
{
    QVN_EXPECTS(options.carrier_plan != nullptr);
    if (options.backend != tsduck_backend) { return Chosen{options.device, {}, false}; }
    const auto tuners = inventory();
    const auto listed = tuners ? tuners->list() : std::unexpected(application::TunerError::failed);
    const auto needed = application::PlanSystems().of(*options.carrier_plan);
    const application::DeviceSelection selection;
    if (options.device_named) {
        const auto* named = listed ? named_in(*listed, options.device) : nullptr;
        if (named == nullptr || selection.receives(*named, needed, options.quirks.get())) { return Chosen{options.device, {}, false}; }
        return Chosen{options.device, mismatch_of(*named, needed, options.quirks.get()), true};
    }
    if (!tuners) { return Chosen{options.device, "The tuners of the backend could not be listed; " + options.device + " is used.", false}; }
    if (!listed) {
        return Chosen{options.device, "The tuners could not be listed (" + std::string(application::code_of(listed.error())) + "); " + options.device + " is used.", false};
    }
    if (listed->empty()) { return Chosen{options.device, "No tuner was listed; " + options.device + " is used.", false}; }
    const auto chosen = selection.choose(*listed, needed, options.quirks.get());
    if (!chosen) { return std::unexpected(refusal_of(chosen.error(), options.quirks.get())); }
    if (*chosen == 0) { return Chosen{options.device, {}, false}; }
    const auto& name = (*listed)[*chosen].name;
    return Chosen{name, "The first tuner does not receive what the plan asks for; '" + name + "' does.", false, true};
}

} // namespace qvn::host
