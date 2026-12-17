#include "adapters/usbhost/usbhost_probe.hpp"

#include <utility>

#include "adapters/usbhost/usbhost_session.hpp"

namespace qvn::adapters {

namespace {

using application::ProbeResult;
using application::ProbeStep;
using application::ProbeStepKind;

/// @brief The site the lines of the probe name.
constexpr std::string_view site = "usbhost.probe";

/// @brief The platform this host is built for.
// Chosen at build time.
#if defined(_WIN32)
constexpr application::PassportPlatform host_platform = application::PassportPlatform::windows;
#elif defined(__APPLE__)
constexpr application::PassportPlatform host_platform = application::PassportPlatform::macos;
#else
constexpr application::PassportPlatform host_platform = application::PassportPlatform::linux_dvb;
#endif

/// @brief Describes a delivery system as far as the bridge tells it.
/// @param system The system.
/// @param capabilities What the bridge said of the frontend, when it did.
/// @return The system with the limits and abilities that make sense for it.
application::ReceptionSystem reception_of(application::DeliverySystem system, const std::optional<BridgeCapabilities>& capabilities)
{
    const auto& traits = application::traits_of(system);
    application::ReceptionSystem described{.system = system, .frequency_hertz = std::nullopt, .symbol_rate = std::nullopt, .bandwidths_hertz = {},
        .modulations = {}, .features = {}};
    if (!capabilities) { return described; }
    described.frequency_hertz = capabilities->frequency_hertz;
    if (traits.symbol_rate) { described.symbol_rate = capabilities->symbol_rate; }
    if (traits.pipes) { described.features.multiple_plp = capabilities->multiple_plp; }
    described.features.fec_auto = capabilities->fec_auto;
    return described;
}

/// @brief Names the identity of the device from what the bridge told.
/// @param description What the bridge said of its tuner.
/// @param ordinal The position of the device in the inventory.
/// @return The identity.
application::DeviceIdentity identity_of(const BridgeDescription& description, std::size_t ordinal)
{
    application::DeviceIdentity identity{.ordinal = ordinal, .vendor_id = std::nullopt, .product_id = std::nullopt,
        .model = application::DeviceText(description.name), .driver = {}};
    if (const auto& capabilities = description.capabilities) {
        identity.vendor_id = capabilities->vendor_id;
        identity.product_id = capabilities->product_id;
        if (capabilities->driver) { identity.driver.name = application::DeviceText(*capabilities->driver); }
    }
    return identity;
}

} // namespace

std::expected<application::DevicePassport, application::TunerError> UsbHostProbe::probe(const application::TunerDevice&, std::size_t ordinal) const
{
    UsbHostSession session(source_, 0, wait_, diagnostics_);
    const auto described = session.describe();
    if (!described) {
        diagnostics_.debug(site, "Tuner {} could not be described: {}.", ordinal, application::code_of(described.error()));
        return std::unexpected(described.error());
    }
    if (!*described) { return std::unexpected(application::TunerError::gone); }
    const BridgeDescription& description = **described;

    application::DevicePassport passport{.platform = host_platform, .device = identity_of(description, ordinal),
        .systems = {}, .measures = {}, .tuner_group = std::nullopt, .steps = {}, .notices = {}, .trial = std::nullopt};
    for (const auto system : description.systems) {
        passport.systems.push_back(reception_of(system, description.capabilities));
    }
    passport.steps = {ProbeStep{ProbeStepKind::open, ProbeResult::ok, std::nullopt}, ProbeStep{ProbeStepKind::info, ProbeResult::ok, std::nullopt},
        ProbeStep{ProbeStepKind::delivery_systems, description.systems.empty() ? ProbeResult::unsupported : ProbeResult::ok, std::nullopt},
        ProbeStep{ProbeStepKind::statistics, ProbeResult::skipped, std::nullopt}};
    return passport;
}

} // namespace qvn::adapters