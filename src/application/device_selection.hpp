#pragma once

#include <cstddef>
#include <expected>
#include <span>
#include <vector>

#include "application/carrier_plan.hpp"
#include "application/device_inventory.hpp"
#include "application/device_passport.hpp"
#include "application/device_quirks.hpp"

namespace qvn::application {

/// @brief Names the delivery systems a plan asks for.
class PlanSystems final {
public:
    /// @brief Collects the system of every candidate carrier of the plan.
    /// @param plan The plan.
    /// @return The systems, each once, in the order the carriers first need them.
    [[nodiscard]] std::vector<DeliverySystem> of(const CarrierPlan& plan) const;
};

/// @brief Holds what a refusal to choose a device says.
struct DeviceRefusal {
    /// @brief The systems the plan asks for.
    std::vector<DeliverySystem> needed;
    /// @brief The devices that were looked at.
    std::vector<TunerDevice> found;
};

/// @brief Chooses the device a plan is scanned on.
class DeviceSelection final {
public:
    /// @brief Finds the first device that receives a system the plan asks for.
    /// @details A device receives the systems it lists, less those its quirk removes; a name the library does not know is ignored.
    /// A device that lists no system is taken for one that receives anything.
    /// @param devices The devices, in the order of the inventory.
    /// @param needed The systems the plan asks for.
    /// @param quirks The quirks of the known devices, or null for none.
    /// @return The position of the device, or the refusal that names the devices looked at and the systems asked.
    [[nodiscard]] std::expected<std::size_t, DeviceRefusal> choose(std::span<const TunerDevice> devices, std::span<const DeliverySystem> needed,
        const DeviceQuirkTable* quirks) const;

    /// @brief Tells whether a device receives a system the plan asks for.
    /// @param device The device.
    /// @param needed The systems the plan asks for.
    /// @param quirks The quirks of the known devices, or null for none.
    /// @return True when the device receives one of them, or lists no system and so cannot be judged.
    [[nodiscard]] bool receives(const TunerDevice& device, std::span<const DeliverySystem> needed, const DeviceQuirkTable* quirks) const;

    /// @brief Lists the systems a device receives, less those its quirk says it cannot tune.
    /// @param device The device.
    /// @param quirks The quirks of the known devices, or null for none.
    /// @return The systems of the device that the library names, in the order it lists them.
    [[nodiscard]] std::vector<DeliverySystem> received(const TunerDevice& device, const DeviceQuirkTable* quirks) const;
};

} // namespace qvn::application
