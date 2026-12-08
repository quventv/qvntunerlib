#pragma once

#include <stdexcept>
#include <functional>
#include <utility>
#include "adapters/tsduck/tsduck_platform.hpp"
#include "application/device_inventory.hpp"

namespace qvn::adapters {

/// @brief Lists tuners with the injected platform's USB identification.
class TsduckDeviceInventory final : public application::DeviceInventory {
public:
    /// @brief A discovered tuner and its independently selectable device path.
    struct Candidate {
        /// @brief The reported device metadata.
        application::TunerDevice device;
        /// @brief The stable platform selector, when supplied.
        std::string path;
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

private:
    std::shared_ptr<const TsduckPlatform> platform_;
    Reader reader_;
};

} // namespace qvn::adapters
