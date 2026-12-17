#pragma once

#include <cstddef>
#include <memory>

#include "application/tuner_backend.hpp"

namespace qvn::adapters {

class TsduckPlatform;

/// @brief Receives through a TSDuck tuner.
class TsduckBackend final : public application::TunerBackend {
public:
    /// @brief Initializes the backend.
    /// @param request TSDuck tuner name and lock timeout.
    /// @param platform The shared platform; null is refused.
    TsduckBackend(application::BackendRequest request, std::shared_ptr<const TsduckPlatform> platform);

    /// @inheritdoc
    [[nodiscard]] std::size_t tuners() const override { return 1; }
    /// @inheritdoc
    [[nodiscard]] std::unique_ptr<application::Tuner> tuner(std::size_t index) const override;
    /// @inheritdoc
    [[nodiscard]] std::unique_ptr<application::ReceptionFactory> reception(const application::ReceptionParts& parts) const override;
    /// @inheritdoc
    [[nodiscard]] std::unique_ptr<application::DeviceInventory> inventory() const override;

private:
    application::BackendRequest request_;
    std::shared_ptr<const TsduckPlatform> platform_;
};

/// @brief Receives a recorded transport stream as one tuner.
class TsFileBackend final : public application::TunerBackend {
public:
    /// @brief Initializes the backend.
    /// @param request The path of the recording.
    explicit TsFileBackend(application::BackendRequest request);

    /// @inheritdoc
    [[nodiscard]] std::size_t tuners() const override { return 1; }
    /// @inheritdoc
    [[nodiscard]] std::unique_ptr<application::Tuner> tuner(std::size_t index) const override;
    /// @inheritdoc
    [[nodiscard]] std::unique_ptr<application::ReceptionFactory> reception(const application::ReceptionParts& parts) const override;
    /// @inheritdoc
    [[nodiscard]] std::unique_ptr<application::DeviceInventory> inventory() const override;

private:
    application::BackendRequest request_;
};

} // namespace qvn::adapters
