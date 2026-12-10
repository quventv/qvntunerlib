#pragma once

#include <cstddef>
#include <expected>
#include <memory>
#include <vector>

#include "adapters/simulated/simulated_air.hpp"
#include "application/tuner_backend.hpp"

namespace qvn::adapters {

/// @brief Serves tuners, an inventory and a reception from a list of passports, for tests that need devices the bench lacks.
/// @details Each passport is one tuner. What a tuner can tune follows its passport (see `SimulatedAir`); nothing here reads hardware.
/// The reception is the transport stream of the carrier and nothing else: no signal readings, no guide tables and no network time are
/// published, and the service filter keeps every packet, not only those of one service. A device that lists no model twice is named
/// by its model; two of one model are told apart as `<model> #<position>`.
class SimulatedBackend final : public application::TunerBackend {
public:
    /// @brief Makes a backend.
    /// @param devices The passports of the devices, in tuner order.
    /// @param carriers The carriers that exist on the air.
    /// @param rules What the simulation concludes from the passports.
    /// @return The backend, or `duplicate_carrier` when two carriers share a frequency.
    [[nodiscard]] static std::expected<std::unique_ptr<SimulatedBackend>, SimulationFault> make(std::vector<application::DevicePassport> devices,
        std::vector<SimulatedCarrier> carriers, SimulatedRules rules = {});

    /// @inheritdoc
    [[nodiscard]] std::size_t tuners() const override;
    /// @inheritdoc
    [[nodiscard]] std::unique_ptr<application::Tuner> tuner(std::size_t index) const override;
    /// @inheritdoc
    [[nodiscard]] std::unique_ptr<application::ReceptionFactory> reception(application::GuideStore& events, application::SignalBoard& signal) const override;
    /// @inheritdoc
    [[nodiscard]] std::unique_ptr<application::DeviceInventory> inventory() const override;

private:
    explicit SimulatedBackend(std::shared_ptr<SimulatedAir> air);

    std::shared_ptr<SimulatedAir> air_;
};

} // namespace qvn::adapters