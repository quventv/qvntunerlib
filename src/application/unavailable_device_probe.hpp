#pragma once

#include <cstddef>
#include <expected>

#include "application/device_capability_probe.hpp"

namespace qvn::application {

/// @brief Answers every probe with the refusal it was given, for a platform that reads no passport.
/// @details A caller never tests for a missing probe: a platform that cannot read a passport hands this one over, and the route
/// that asks it answers the refusal like any other failed probe.
class UnavailableDeviceProbe final : public DeviceCapabilityProbe {
public:
    /// @brief Names the refusal.
    /// @param refusal What every probe answers.
    explicit UnavailableDeviceProbe(TunerError refusal = TunerError::failed) noexcept : refusal_(refusal) {}

    /// @brief Refuses the probe.
    /// @param device The device, which is not read.
    /// @param ordinal The position of the device, which is not read.
    /// @return The refusal.
    [[nodiscard]] std::expected<DevicePassport, TunerError> probe(const TunerDevice& device, std::size_t ordinal) const override
    {
        static_cast<void>(device);
        static_cast<void>(ordinal);
        return std::unexpected(refusal_);
    }

private:
    TunerError refusal_;
};

} // namespace qvn::application