#include "host/passport_services.hpp"

#include <utility>

#include "delivery/device_routes.hpp"
#include "domain/contract.hpp"
#include "host/platform_device_probe.hpp"

namespace qvn::host {

namespace {

/// @brief Checks the port of the parts before anything is built on it.
/// @param parts The parts.
/// @return A copy of the parts.
/// @pre The port is not null.
PassportServices::Parts required(const PassportServices::Parts& parts)
{
    QVN_EXPECTS(parts.diagnostics != nullptr);
    return parts;
}

} // namespace

PassportServices::PassportServices(const Parts& parts, const Options& options)
    : parts_(required(parts)), platform_(PlatformDeviceProbe().make({parts_.diagnostics, options.source, options.wait}))
{
    if (options.quirks) { quirked_.emplace(*platform_, application::DeviceQuirkTable(*options.quirks)); }
    const application::DeviceCapabilityProbe& read = quirked_ ? static_cast<const application::DeviceCapabilityProbe&>(*quirked_) : *platform_;
    cached_.emplace(read, parts_.steady, options.lifetime);
}

const application::DeviceCapabilityProbe& PassportServices::probe() const noexcept
{
    return *cached_;
}

delivery::NativeApiFrontend::RouteGroups PassportServices::routes()
{
    return {std::make_shared<delivery::DeviceRoutes>(parts_.inventory, probe(), parts_.diagnostics)};
}

} // namespace qvn::host