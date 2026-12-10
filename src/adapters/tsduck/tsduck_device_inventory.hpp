#pragma once

#include <cstddef>
#include <optional>
#include <stdexcept>
#include <functional>
#include <utility>
#include <vector>
#include "adapters/tsduck/tsduck_platform.hpp"
#include "application/device_inventory.hpp"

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

    /// @brief Initializes the inventory with a platform and reader.
    /// @param platform The platform; null is refused.
    /// @param reader The device reader; empty is refused.
    TsduckDeviceInventory(std::shared_ptr<const TsduckPlatform> platform, Reader reader);

    /// @brief Gets tuners now, asking on a thread of its own.
    [[nodiscard]] std::expected<std::vector<application::TunerDevice>, application::TunerError> list() const override;

    /// @brief Gets the devices as the platform reports them, with their selectors, asking on a thread of its own.
    /// @param with_topology Whether to read the topology of each device too, on that thread with the platform entered.
    /// @return The devices in the order `list` gives them, or why they could not be read.
    [[nodiscard]] std::expected<std::vector<Candidate>, application::TunerError> candidates(bool with_topology) const;

private:
    std::shared_ptr<const TsduckPlatform> platform_;
    Reader reader_;
};

} // namespace qvn::adapters
