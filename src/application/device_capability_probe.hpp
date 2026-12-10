#pragma once

#include <expected>

#include "application/device_inventory.hpp"
#include "application/device_passport.hpp"

namespace qvn::application {

/// @brief Reads what a tuner can do, one implementation for each way the system exposes it.
class DeviceCapabilityProbe {
public:
    virtual ~DeviceCapabilityProbe() = default;

    /// @brief Reads the passport of a device without writing any property or holding the tuner.
    /// @param device The device, as the inventory lists it.
    /// @param ordinal The position of the device in the inventory.
    /// @return The passport, with each step that did not read what it asked recorded in it, or the failure when not even
    /// the identity could be read.
    [[nodiscard]] virtual std::expected<DevicePassport, TunerError> probe(const TunerDevice& device, std::size_t ordinal) const = 0;

protected:
    DeviceCapabilityProbe() = default;
    DeviceCapabilityProbe(const DeviceCapabilityProbe&) = default;
    DeviceCapabilityProbe& operator=(const DeviceCapabilityProbe&) = default;
};

} // namespace qvn::application
