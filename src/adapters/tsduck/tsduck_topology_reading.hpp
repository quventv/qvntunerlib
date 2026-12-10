#pragma once

#include "application/topology_passport_probe.hpp"

namespace qvn::adapters {

/// @brief Reads the topology of a tuner device through the TSDuck C ABI bridge.
class TsduckTopologyReading final : public application::DeviceTopologyReading {
public:
    /// @brief Loads the bridge.
    /// @exception std::runtime_error The bridge could not be loaded.
    TsduckTopologyReading();

    /// @inheritdoc
    [[nodiscard]] std::expected<application::DeviceTopologyFacts, application::TunerError> read(std::size_t ordinal) const override;
};

} // namespace qvn::adapters