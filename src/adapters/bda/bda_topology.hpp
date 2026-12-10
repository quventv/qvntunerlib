#pragma once

#include <cstdint>
#include <optional>
#include <string_view>

namespace qvn::adapters {

/// @brief What the filter of a BDA tuner device says of its nodes.
struct BdaTopology {
    /// @brief The nodes of the filter that tune a digital demodulator.
    std::uint16_t demodulator_nodes = 0;
    /// @brief Whether a node of the filter reports signal statistics.
    bool signal_statistics = false;
};

/// @brief Reads the topology of a BDA tuner filter without connecting a graph or writing a property.
class BdaTopologyReader final {
public:
    /// @brief Reads the nodes of the filter a device path names.
    /// @param path The display name of the device moniker, in UTF-8.
    /// @return The topology, or nothing when the path does not bind or the filter exposes no topology.
    /// @details COM must be initialized on the calling thread.
    [[nodiscard]] std::optional<BdaTopology> read(std::string_view path) const;
};

} // namespace qvn::adapters
