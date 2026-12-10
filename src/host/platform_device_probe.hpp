#pragma once

#include <memory>

#include "application/device_capability_probe.hpp"

namespace qvn::host {

/// @brief Makes the probe that reads the passport of a tuner through the interface this platform exposes.
class PlatformDeviceProbe final {
public:
    /// @brief Makes the probe.
    /// @return The probe, or nothing on a platform whose probe this build does not hold.
    [[nodiscard]] std::unique_ptr<application::DeviceCapabilityProbe> make() const;
};

} // namespace qvn::host
