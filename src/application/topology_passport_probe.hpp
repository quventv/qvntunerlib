#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>

#include "application/device_capability_probe.hpp"
#include "application/diagnostics.hpp"

namespace qvn::application {

/// @brief Holds what a platform read of the topology of one tuner device without opening a graph.
struct DeviceTopologyFacts {
    /// @brief The USB vendor, when the platform read a valid identifier.
    std::optional<std::uint16_t> vendor_id;
    /// @brief The USB product, when the platform read a valid identifier.
    std::optional<std::uint16_t> product_id;
    /// @brief The demodulator nodes of the tuner filter of the device.
    std::uint16_t demodulator_nodes = 0;
    /// @brief The number of the receiver the filter stands on, from 1, or zero for a filter on its own.
    std::uint16_t tuner_group = 0;
    /// @brief Whether a node of the filter offers the interface that reads signal statistics.
    bool signal_statistics = false;
    /// @brief Whether the model has a vendor extension of its own.
    bool vendor_extension = false;
    /// @brief The provider of the driver package, empty when it was not read.
    std::string driver_name;
    /// @brief The version of the driver package, empty when it was not read.
    std::string driver_version;
};

/// @brief Reads the topology of the tuner devices a platform lists.
class DeviceTopologyReading {
public:
    /// @brief Destroys the port.
    virtual ~DeviceTopologyReading() = default;

    /// @brief Reads the topology of one device.
    /// @param ordinal The position of the device in the inventory.
    /// @return The facts, or why the platform could not read them: `gone` for a position the inventory does not list.
    [[nodiscard]] virtual std::expected<DeviceTopologyFacts, TunerError> read(std::size_t ordinal) const = 0;

protected:
    /// @brief Makes the base of a reading.
    DeviceTopologyReading() = default;

    /// @brief Copies the base of a reading.
    DeviceTopologyReading(const DeviceTopologyReading&) = default;

    /// @brief Assigns the base of a reading.
    DeviceTopologyReading& operator=(const DeviceTopologyReading&) = default;
};

/// @brief Writes the passport of a Windows device from the topology the platform read and the systems the inventory lists.
/// @details Nothing is tuned and no property is written: each step the passport records says whether the topology told it. The group
/// of tuners is kept as a fact, since no reading says whether a group shares a demodulator.
class TopologyPassportProbe final : public DeviceCapabilityProbe {
public:
    /// @brief Binds the ports.
    /// @param reading Reads the topology; it must outlive this probe.
    /// @param diagnostics Takes the lines the probe writes; it must outlive this probe.
    TopologyPassportProbe(const DeviceTopologyReading& reading, Diagnostics& diagnostics) noexcept : reading_(reading), diagnostics_(diagnostics) {}

    /// @brief Reads the passport of a device.
    /// @param device The device, as the inventory lists it.
    /// @param ordinal The position of the device in the inventory.
    /// @return The passport, or why the topology could not be read.
    [[nodiscard]] std::expected<DevicePassport, TunerError> probe(const TunerDevice& device, std::size_t ordinal) const override;

private:
    /// @brief Reads the topology.
    const DeviceTopologyReading& reading_;
    /// @brief Takes the lines.
    Diagnostics& diagnostics_;
};

} // namespace qvn::application