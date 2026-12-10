#include "host/platform_device_probe.hpp"

namespace qvn::host {

std::unique_ptr<application::DeviceCapabilityProbe> PlatformDeviceProbe::make([[maybe_unused]] std::shared_ptr<application::Diagnostics> diagnostics) const
{
    return nullptr;
}

} // namespace qvn::host
