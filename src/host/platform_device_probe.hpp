#pragma once

#include <chrono>
#include <memory>
#include <string>

#include "application/device_capability_probe.hpp"
#include "application/diagnostics.hpp"
#include "application/tuner.hpp"

namespace qvn::host {

/// @brief Holds what a platform leaf may need to build its probe.
struct DeviceProbeRequest {
    /// @brief Takes the lines the probe writes; a precondition, it is not null.
    std::shared_ptr<application::Diagnostics> diagnostics;
    /// @brief The device or socket the host was asked to read, for a leaf that reads one source.
    std::string source;
    /// @brief The longest wait a leaf that opens a session makes; the default lock wait unless it is told one.
    std::chrono::milliseconds wait{application::default_lock_wait};
};

/// @brief Makes the probe that reads the passport of a tuner through the interface this platform exposes.
class PlatformDeviceProbe final {
public:
    /// @brief Makes the probe.
    /// @param request What the leaf of the platform needs.
    /// @return The probe, never null: a platform that has no leaf gets one whose `support` says so, and a leaf that cannot start gets
    /// one that fails every device.
    [[nodiscard]] std::unique_ptr<application::DeviceCapabilityProbe> make(DeviceProbeRequest request) const;
};

} // namespace qvn::host