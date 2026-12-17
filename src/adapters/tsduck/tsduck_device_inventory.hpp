#pragma once

#include <cstddef>
#include <expected>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "adapters/tsduck/tsduck_platform.hpp"
#include "application/device_inventory.hpp"
#include "application/diagnostics.hpp"

namespace qvn::adapters {

/// @brief Lists tuners with the injected platform's USB identification.
class TsduckDeviceInventory final : public application::DeviceInventory {
public:
    /// @brief The most devices an inventory lists; a platform that reports more is refused as a whole.
    static constexpr std::size_t most_devices = 256;

    /// @brief A discovered tuner and its independently selectable device path.
    struct Candidate {
        /// @brief The reported device metadata.
        application::TunerDevice device;
        /// @brief The stable platform selector, when supplied.
        std::string path;
        /// @brief What the platform read of the device's topology, when it was asked to and could.
        std::optional<DeviceTopology> topology{};
    };

    /// @brief Reads devices from the platform on the inventory thread.
    using Reader = std::function<std::expected<std::vector<Candidate>, application::TunerError>(const TsduckPlatform&)>;

    /// @brief Initializes the inventory with a shared platform.
    /// @param platform The platform; null is refused.
    explicit TsduckDeviceInventory(std::shared_ptr<const TsduckPlatform> platform);

    /// @brief Initializes the inventory with a shared platform and the source the backend receives from.
    /// @param platform The platform; null is refused.
    /// @param source The tuner the backend receives from: a name as the inventory writes it, or a position as `:<n>`.
    /// @param diagnostics Takes the line of a reading that threw; null writes none.
    TsduckDeviceInventory(std::shared_ptr<const TsduckPlatform> platform, std::string source,
        std::shared_ptr<application::Diagnostics> diagnostics = {});

    /// @brief Initializes the inventory with a platform and reader.
    /// @param platform The platform; null is refused.
    /// @param reader The device reader; empty is refused.
    /// @param diagnostics Takes the line of a reading that threw; null writes none.
    TsduckDeviceInventory(std::shared_ptr<const TsduckPlatform> platform, Reader reader,
        std::shared_ptr<application::Diagnostics> diagnostics = {});

    /// @brief Gets tuners now, asking on a thread of its own.
    /// @return The tuners with names that tell them apart, or why they could not be read or named.
    [[nodiscard]] std::expected<std::vector<application::TunerDevice>, application::TunerError> list() const override;

    /// @inheritdoc
    /// @details The one tuner of the backend is made on the device its source names.
    [[nodiscard]] std::optional<std::size_t> device_of_tuner(std::size_t tuner, std::span<const application::TunerDevice> listed) const override;

    /// @brief Gets the devices as the platform reports them, with their selectors, asking on a thread of its own.
    /// @return The devices in the order `list` gives them before it makes their names selectable, or why they could not be read.
    [[nodiscard]] std::expected<std::vector<Candidate>, application::TunerError> candidates() const;

    /// @brief Gets the devices as `candidates` does and reads the topology of each on that thread, with the platform entered.
    /// @return The devices with their topologies and the groups of the receivers they share, or why they could not be read.
    [[nodiscard]] std::expected<std::vector<Candidate>, application::TunerError> candidates_with_topology() const;

    /// @brief Gets the devices as `list` gives them, each with its topology, from one reading of the platform.
    /// @return The devices whose names are selectable and whose topologies were read, in the order `list` gives them, or why they
    /// could not be read or named.
    [[nodiscard]] std::expected<std::vector<Candidate>, application::TunerError> selectable_with_topology() const;

private:
    /// @brief Names whether a reading asks the platform for the topology of each device.
    enum class Reading { devices, devices_and_topology };

    /// @brief Reads the devices on a thread of its own.
    /// @param reading What to read.
    /// @return The devices, or why they could not be read.
    [[nodiscard]] std::expected<std::vector<Candidate>, application::TunerError> read(Reading reading) const;

    std::shared_ptr<const TsduckPlatform> platform_;
    Reader reader_;
    std::string source_ = ":0";
    std::shared_ptr<application::Diagnostics> diagnostics_;
};

} // namespace qvn::adapters
