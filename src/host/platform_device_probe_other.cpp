#include "host/platform_device_probe.hpp"

#include "application/unavailable_device_probe.hpp"

namespace qvn::host {

std::unique_ptr<application::DeviceCapabilityProbe> PlatformDeviceProbe::make(DeviceProbeRequest) const
{
    return std::make_unique<application::UnsupportedDeviceProbe>();
}

} // namespace qvn::host
