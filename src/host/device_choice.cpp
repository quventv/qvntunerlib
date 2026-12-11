#include "host/device_choice.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstddef>
#include <span>
#include <string_view>
#include <system_error>
#include <utility>

#include "application/device_selection.hpp"
#include "domain/contract.hpp"

namespace qvn::host {

namespace {

/// @brief The backend whose source names a tuner among those the machine lists.
constexpr std::string_view tsduck_backend = "tsduck";

/// @brief Compares two texts without regard to the case of ASCII letters.
bool same_text(std::string_view left, std::string_view right)
{
    return std::ranges::equal(left, right, [](char a, char b) {
        return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
    });
}

/// @brief Finds the listed tuner a source names.
/// @param devices The listed tuners.
/// @param source A name as the inventory writes it, or a position as `:<n>`.
/// @return The tuner, or null when the source names none.
const application::TunerDevice* named_in(std::span<const application::TunerDevice> devices, std::string_view source)
{
    if (source.size() > 1 && source.front() == ':') {
        const auto digits = source.substr(1);
        std::size_t position = 0;
        const auto [end, error] = std::from_chars(digits.data(), digits.data() + digits.size(), position);
        if (error != std::errc{} || end != digits.data() + digits.size() || position >= devices.size()) { return nullptr; }
        return &devices[position];
    }
    const auto found = std::ranges::find_if(devices, [source](const application::TunerDevice& each) { return same_text(each.name, source); });
    return found == devices.end() ? nullptr : &*found;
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
        return Chosen{options.device, selection.describe_mismatch(*named, needed, options.quirks.get()), true};
    }
    if (!tuners) { return Chosen{options.device, "The tuners of the backend could not be listed; " + options.device + " is used.", false}; }
    if (!listed) {
        return Chosen{options.device, "The tuners could not be listed (" + std::string(application::code_of(listed.error())) + "); " + options.device + " is used.", false};
    }
    if (listed->empty()) { return Chosen{options.device, "No tuner was listed; " + options.device + " is used.", false}; }
    const auto chosen = selection.choose(*listed, needed, options.quirks.get());
    if (!chosen) { return std::unexpected(selection.describe(chosen.error(), options.quirks.get())); }
    if (*chosen == 0) { return Chosen{options.device, {}, false}; }
    const auto& name = (*listed)[*chosen].name;
    return Chosen{name, "The first tuner does not receive what the plan asks for; '" + name + "' does.", false};
}

} // namespace qvn::host
