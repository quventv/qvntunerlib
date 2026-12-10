#pragma once

#include <chrono>
#include <cstddef>
#include <expected>
#include <map>
#include <mutex>

#include "application/device_capability_probe.hpp"
#include "application/device_passport.hpp"
#include "application/steady_clock.hpp"

namespace qvn::application {

/// @brief Keeps the passport each tuner gave, so that a request does not read the machine again.
/// @details A passport is kept for one tuner ordinal while the inventory lists the same device there and the lifetime has
/// not passed. What a passport states of the tuner is fixed: the name, the delivery systems, the limits of frequency and
/// symbol rate, the driver, the group of tuners and the measures a platform declares for every tuner of the model (Windows,
/// macOS and the network). One part depends on the state of the tuner when it is read: a Linux frontend gives the scale of its
/// statistics, which makes the measures, only after its first lock, so a Linux passport whose statistics step did not end
/// well may be early and is never kept (`linux_frontend_probe_tests.cpp`, "A frontend that reports no statistic is noted
/// and its step is unsupported"). A probe that failed, and a passport holding a step that failed, are never kept either, so
/// the next request reads again. At most `max_entries` ordinals are kept. The probe may be called from any thread; two calls
/// that miss together both read the machine. The probe it wraps and the clock must outlive it.
class CachedDeviceProbe final : public DeviceCapabilityProbe {
public:
    /// @brief How long a passport is kept when the host does not say.
    static constexpr std::chrono::milliseconds default_lifetime{std::chrono::minutes(10)};
    /// @brief The most tuner ordinals kept.
    static constexpr std::size_t max_entries = 64;

    /// @brief Makes a cache over a probe.
    /// @param inner The probe that reads the machine.
    /// @param clock The clock the lifetime is measured on.
    /// @param lifetime How long a passport is kept; zero or less keeps none.
    CachedDeviceProbe(const DeviceCapabilityProbe& inner, const SteadyClock& clock, std::chrono::milliseconds lifetime) noexcept
        : inner_(inner), clock_(clock), lifetime_(lifetime)
    {
    }

    /// @brief Gets the probe whose answers are kept.
    /// @return The probe given at construction.
    [[nodiscard]] const DeviceCapabilityProbe& inner() const noexcept { return inner_; }

    /// @brief Tells whether the wrapped probe reads passports.
    /// @return What the wrapped probe says.
    [[nodiscard]] PassportSupport support() const noexcept override { return inner_.support(); }

    /// @brief Gets the passport of a tuner, kept or read.
    /// @param device The device the inventory lists at the ordinal now.
    /// @param ordinal The ordinal of the tuner.
    /// @return The passport, or what the wrapped probe refused with.
    [[nodiscard]] std::expected<DevicePassport, TunerError> probe(const TunerDevice& device, std::size_t ordinal) const override;

private:
    struct Entry {
        TunerDevice device;
        DevicePassport passport;
        SteadyClock::time_point read_at;
    };

    const DeviceCapabilityProbe& inner_;
    const SteadyClock& clock_;
    std::chrono::milliseconds lifetime_;
    mutable std::mutex mutex_;
    mutable std::map<std::size_t, Entry> entries_;
};

} // namespace qvn::application
