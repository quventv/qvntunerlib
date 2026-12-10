#include "host/passport_services.hpp"

#include <stdexcept>
#include <utility>

#include "delivery/device_routes.hpp"
#include "host/platform_device_probe.hpp"

namespace qvn::host {

namespace {

/// @brief Gives the port of the parts, refusing a null one before a probe is built on it.
const std::shared_ptr<application::Diagnostics>& checked(const PassportServices::Parts& parts)
{
    if (!parts.diagnostics) { throw std::invalid_argument("passport services diagnostics"); }
    return parts.diagnostics;
}

} // namespace

PassportServices::PassportServices(const Parts& parts, const Options& options)
    : parts_(parts), platform_(PlatformDeviceProbe().make({checked(parts), options.source, options.wait}))
{
    if (options.quirks) { quirked_.emplace(*platform_, application::DeviceQuirkTable(*options.quirks)); }
}

const application::DeviceCapabilityProbe& PassportServices::probe() const noexcept
{
    if (quirked_) { return *quirked_; }
    return *platform_;
}

delivery::NativeApiFrontend::RouteGroups PassportServices::routes()
{
    return {std::make_shared<delivery::DeviceRoutes>(parts_.inventory, probe(), parts_.diagnostics)};
}

} // namespace qvn::host