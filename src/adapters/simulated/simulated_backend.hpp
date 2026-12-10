#pragma once

#include <cstddef>
#include <memory>
#include <vector>

#include "adapters/simulated/simulated_air.hpp"
#include "application/tuner_backend.hpp"

namespace qvn::adapters {

/// @brief Serves tuners, an inventory and a reception from a list of passports, for tests that need devices the bench lacks.
/// @details Each passport is one tuner. What a tuner can tune follows its passport (see `SimulatedAir`); nothing here reads hardware.
class SimulatedBackend final : public application::TunerBackend {
public:
    /// @brief Makes a backend.
    /// @param devices The passports of the devices, in tuner order.
    /// @param carriers The carriers that exist on the air.
    /// @exception std::invalid_argument Two carriers share a frequency.
    SimulatedBackend(std::vector<application::DevicePassport> devices, std::vector<SimulatedCarrier> carriers);

    /// @inheritdoc
    [[nodiscard]] std::size_t tuners() const override;
    /// @inheritdoc
    [[nodiscard]] std::unique_ptr<application::Tuner> tuner(std::size_t index) const override;
    /// @inheritdoc
    [[nodiscard]] std::unique_ptr<application::ReceptionFactory> reception(application::GuideStore& events, application::SignalBoard& signal) const override;
    /// @inheritdoc
    [[nodiscard]] std::unique_ptr<application::DeviceInventory> inventory() const override;

private:
    std::shared_ptr<SimulatedAir> air_;
};

} // namespace qvn::adapters