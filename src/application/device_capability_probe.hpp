#pragma once

#include <expected>

#include "application/device_inventory.hpp"
#include "application/device_passport.hpp"

namespace qvn::application {

/// @brief Says whether a platform reads passports at all.
enum class PassportSupport {
    /// @brief The platform reads a passport; a probe that fails then fails with the reason of the failure.
    read,
    /// @brief This platform has no way to read a passport.
    unsupported,
};

/// @brief Reads what a tuner can do, one implementation for each way the system exposes it.
class DeviceCapabilityProbe {
public:
    virtual ~DeviceCapabilityProbe() = default;

    /// @brief Says whether the platform of this probe reads passports.
    /// @return `read` unless the platform has no way to read one.
    [[nodiscard]] virtual PassportSupport support() const noexcept { return PassportSupport::read; }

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
