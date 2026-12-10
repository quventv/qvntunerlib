#pragma once

#include <chrono>
#include <memory>
#include <optional>
#include <string>

#include "application/cached_device_probe.hpp"
#include "application/device_capability_probe.hpp"
#include "application/device_inventory.hpp"
#include "application/device_quirks.hpp"
#include "application/diagnostics.hpp"
#include "application/steady_clock.hpp"
#include "application/tuner.hpp"
#include "delivery/native_api_frontend.hpp"

namespace qvn::host {

/// @brief What the passports of a host are made of: the probe of its platform, the quirks laid over it, the cache that keeps what it read and the route that serves them.
/// @details The probe is the one `PlatformDeviceProbe` makes, never null; when the host was given a quirk table it is wrapped by
/// `QuirkedDeviceProbe`, and without one the platform probe answers alone. A `CachedDeviceProbe` keeps what either read, so that a
/// request does not read the machine again. Destroy it after the frontend that mounts its routes.
class PassportServices final {
public:
    /// @brief What the passports read from the host; the references outlive the services.
    struct Parts {
        /// @brief The devices whose positions the route uses.
        const application::DeviceInventory& inventory;
        /// @brief The clock the lifetime of a kept passport is measured on.
        const application::SteadyClock& steady;
        /// @brief Takes the lines of the probe and of the route.
        std::shared_ptr<application::Diagnostics> diagnostics;
    };

    /// @brief Sets what the platform leaf and the quirks need.
    struct Options {
        /// @brief The device or socket the host was asked to read.
        std::string source;
        /// @brief The longest wait a leaf that opens a session makes; the default lock wait unless it is told one.
        std::chrono::milliseconds wait{application::default_lock_wait};
        /// @brief The quirks laid over the probe; empty for none.
        std::shared_ptr<const application::DeviceQuirkTable> quirks;
        /// @brief How long the passport of a tuner is kept; zero keeps none.
        std::chrono::milliseconds lifetime{application::CachedDeviceProbe::default_lifetime};
    };

    /// @brief Makes the probe of the platform and the quirks over it.
    /// @param parts What the passports read.
    /// @param options How the probe is made.
    /// @pre The diagnostics port is not null.
    PassportServices(const Parts& parts, const Options& options);

    PassportServices(const PassportServices&) = delete;
    PassportServices& operator=(const PassportServices&) = delete;

    /// @brief Gets the probe the route asks, the platform's or the quirked one.
    /// @return The probe.
    [[nodiscard]] const application::DeviceCapabilityProbe& probe() const noexcept;

    /// @brief Makes the group of device routes.
    /// @details Call it once: the group holds a reference to these services.
    /// @return The group.
    [[nodiscard]] delivery::NativeApiFrontend::RouteGroups routes();

private:
    Parts parts_;
    std::unique_ptr<application::DeviceCapabilityProbe> platform_;
    std::optional<application::QuirkedDeviceProbe> quirked_;
    std::optional<application::CachedDeviceProbe> cached_;
};

} // namespace qvn::host