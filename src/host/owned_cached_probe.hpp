#pragma once

#include <chrono>
#include <expected>
#include <memory>
#include <utility>

#include "application/cached_device_probe.hpp"
#include "application/device_capability_probe.hpp"
#include "application/steady_clock.hpp"

namespace qvn::host {

/// @brief Keeps the passports a platform probe read, and owns the probe and the clock the keeping reads.
/// @details The cache sits under the quirks of the host: it keeps what the platform read, and a table of quirks is applied to every
/// answer after it, kept or not. See `application::CachedDeviceProbe` for what is kept.
class OwnedCachedProbe final : public application::DeviceCapabilityProbe {
public:
    /// @brief Makes the cache over a probe it owns.
    /// @param inner The probe that reads the machine; not null.
    /// @param clock The clock the lifetime is measured on; not null.
    /// @param lifetime How long a passport is kept.
    OwnedCachedProbe(std::unique_ptr<application::DeviceCapabilityProbe> inner, std::shared_ptr<const application::SteadyClock> clock,
        std::chrono::milliseconds lifetime)
        : inner_(std::move(inner)), clock_(std::move(clock)), cached_(*inner_, *clock_, lifetime)
    {
    }

    /// @brief Tells whether the platform reads passports.
    /// @return What the probe of the platform says.
    [[nodiscard]] application::PassportSupport support() const noexcept override { return cached_.support(); }

    /// @brief Gets the passport of a tuner, kept or read.
    /// @param device The device the inventory lists at the ordinal now.
    /// @param ordinal The ordinal of the tuner.
    /// @return The passport, or what the probe refused with.
    [[nodiscard]] std::expected<application::DevicePassport, application::TunerError> probe(const application::TunerDevice& device,
        std::size_t ordinal) const override
    {
        return cached_.probe(device, ordinal);
    }

private:
    /// @brief The probe that reads the machine.
    std::unique_ptr<application::DeviceCapabilityProbe> inner_;
    /// @brief The clock the lifetime is measured on.
    std::shared_ptr<const application::SteadyClock> clock_;
    /// @brief Keeps the passports.
    application::CachedDeviceProbe cached_;
};

} // namespace qvn::host