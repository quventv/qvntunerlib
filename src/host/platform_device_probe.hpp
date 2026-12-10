#pragma once

#include <memory>

#include "application/device_capability_probe.hpp"
#include "application/diagnostics.hpp"

namespace qvn::host {

/// @brief Makes the probe that reads the passport of a tuner through the interface this platform exposes.
class PlatformDeviceProbe final {
public:
    /// @brief Makes the probe.
    /// @param diagnostics Takes the lines the probe writes; a precondition, it is not null.
    /// @return The probe, never null: a platform whose probe this build does not hold gets one that refuses every device with `failed`.
    [[nodiscard]] std::unique_ptr<application::DeviceCapabilityProbe> make(std::shared_ptr<application::Diagnostics> diagnostics) const;
};

} // namespace qvn::host
