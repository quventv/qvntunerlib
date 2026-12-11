#pragma once

#include <cstddef>
#include <expected>
#include <span>
#include <string>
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

    /// @brief Writes a sentence that tells a person a device receives nothing the plan asks for.
    /// @param device The device.
    /// @param needed The systems the plan asks for.
    /// @param quirks The quirks of the known devices, or null for none.
    /// @return The sentence, which names the device, the systems it receives and the systems asked.
    [[nodiscard]] std::string describe_mismatch(const TunerDevice& device, std::span<const DeliverySystem> needed, const DeviceQuirkTable* quirks) const;

    /// @brief Writes a refusal as a sentence for a person.
    /// @param refusal The refusal.
    /// @return The sentence, which names each device with the systems it receives and the systems the plan asks for.
    [[nodiscard]] std::string describe(const DeviceRefusal& refusal) const;

    /// @brief Writes a refusal as a sentence for a person, with the systems each device receives less those its quirk removes.
    /// @param refusal The refusal.
    /// @param quirks The quirks of the known devices that the choice applied, or null for none.
    /// @return The sentence, which names each device with the systems it receives and the systems the plan asks for.
    [[nodiscard]] std::string describe(const DeviceRefusal& refusal, const DeviceQuirkTable* quirks) const;
};

} // namespace qvn::application
