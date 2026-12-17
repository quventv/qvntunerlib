#pragma once

#include <cstddef>
#include <expected>

#include "application/device_capability_probe.hpp"

namespace qvn::application {

/// @brief Answers every probe with the failure it was given, for a platform that reads passports and cannot now.
/// @details A caller never tests for a missing probe: a platform whose reader failed to start hands this one over, and the route
/// that asks it answers the failure like any other failed probe.
class UnavailableDeviceProbe final : public DeviceCapabilityProbe {
public:
    /// @brief Names the failure.
    /// @param failure What every probe answers.
    explicit UnavailableDeviceProbe(TunerError failure = TunerError::failed) noexcept : failure_(failure) {}

    /// @brief Refuses the probe.
    /// @return The failure.
    [[nodiscard]] std::expected<DevicePassport, TunerError> probe(const TunerDevice&, std::size_t) const override
    {
        return std::unexpected(failure_);
    }

private:
    /// @brief What every probe answers.
    TunerError failure_;
};

/// @brief Stands for a platform that has no way to read a passport.
/// @details It says so through `support`, so a route answers that the passport is not offered, which no tuner failure says; a probe
/// asked all the same fails with `failed`.
class UnsupportedDeviceProbe final : public DeviceCapabilityProbe {
public:
    /// @inheritdoc
    [[nodiscard]] PassportSupport support() const noexcept override { return PassportSupport::unsupported; }

    /// @brief Refuses the probe.
    /// @return `failed`.
    [[nodiscard]] std::expected<DevicePassport, TunerError> probe(const TunerDevice&, std::size_t) const override
    {
        return std::unexpected(TunerError::failed);
    }
};

} // namespace qvn::application