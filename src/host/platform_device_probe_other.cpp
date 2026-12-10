#include "host/platform_device_probe.hpp"

namespace qvn::host {

std::unique_ptr<application::DeviceCapabilityProbe> PlatformDeviceProbe::make() const
{
    return nullptr;
}

} // namespace qvn::host
