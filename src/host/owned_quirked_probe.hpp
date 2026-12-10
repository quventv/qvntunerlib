#pragma once

#include <memory>
#include <utility>

#include "application/device_capability_probe.hpp"
#include "application/device_quirks.hpp"

namespace qvn::host {

/// @brief A probe that owns the probe of the platform and lays a table of quirks over its answers.
/// @details `QuirkedDeviceProbe` borrows the probe it wraps; this class keeps that probe alive for as long as the wrapper lives, so the
/// session can own both as one role.
class OwnedQuirkedProbe final : public application::DeviceCapabilityProbe {
public:
    /// @brief Takes the probe of the platform and the quirks of the known devices.
    /// @param inner The probe that reads the device; not null.
    /// @param table The quirks.
    OwnedQuirkedProbe(std::unique_ptr<application::DeviceCapabilityProbe> inner, application::DeviceQuirkTable table)
        : inner_(std::move(inner)), quirked_(*inner_, std::move(table))
    {
    }

    /// @inheritdoc
    [[nodiscard]] application::PassportSupport support() const noexcept override { return quirked_.support(); }

    /// @inheritdoc
    [[nodiscard]] std::expected<application::DevicePassport, application::TunerError> probe(const application::TunerDevice& device,
        std::size_t ordinal) const override
    {
        return quirked_.probe(device, ordinal);
    }

private:
    std::unique_ptr<application::DeviceCapabilityProbe> inner_;
    application::QuirkedDeviceProbe quirked_;
};

} // namespace qvn::host