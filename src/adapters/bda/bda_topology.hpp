#pragma once

#include <cstdint>
#include <expected>
#include <string_view>
#include <utility>

namespace qvn::adapters {

/// @brief What the filter of a BDA tuner device says of its nodes.
struct BdaTopology {
    /// @brief The nodes of the filter that tune a digital demodulator.
    std::uint16_t demodulator_nodes = 0;
    /// @brief Whether a node of the filter reports signal statistics.
    bool signal_statistics = false;
    /// @brief The nodes whose control interface could not be taken, so that nothing is known of them.
    std::uint16_t unreadable_nodes = 0;
};

/// @brief Names the step at which the topology of a device could not be read.
enum class BdaTopologyStep {
    /// @brief COM could not be initialized on the calling thread.
    initialize_com,
    /// @brief The device path is empty or not valid text.
    display_name,
    /// @brief The binding context could not be made.
    bind_context,
    /// @brief The display name did not parse to a moniker.
    parse_name,
    /// @brief The moniker did not bind to a filter.
    bind_filter,
    /// @brief The filter exposes no topology.
    topology_interface,
    /// @brief The filter would not list its node types.
    node_types,
};

/// @brief Gets the stable name of a step, for the debug line that tells where a topology could not be read.
/// @param step The step.
/// @return The name, such as `bind_filter`.
[[nodiscard]] constexpr std::string_view code_of(BdaTopologyStep step) noexcept
{
    switch (step) {
    case BdaTopologyStep::initialize_com: return "initialize_com";
    case BdaTopologyStep::display_name: return "display_name";
    case BdaTopologyStep::bind_context: return "bind_context";
    case BdaTopologyStep::parse_name: return "parse_name";
    case BdaTopologyStep::bind_filter: return "bind_filter";
    case BdaTopologyStep::topology_interface: return "topology_interface";
    case BdaTopologyStep::node_types: return "node_types";
    }
    std::unreachable();
}

/// @brief Says where a topology could not be read and what the system answered.
struct BdaTopologyError {
    /// @brief The step that failed.
    BdaTopologyStep step;
    /// @brief The result code of the call that failed, as the system gave it.
    std::int32_t result;
};

/// @brief Reads the topology of a BDA tuner filter without connecting a graph or writing a property.
class BdaTopologyReader final {
public:
    /// @brief Reads the nodes of the filter a device path names.
    /// @param path The display name of the device moniker, in UTF-8.
    /// @return The topology, or the step that failed with the system's result code.
    /// @details A thread that already has an apartment keeps it.
    [[nodiscard]] std::expected<BdaTopology, BdaTopologyError> read(std::string_view path) const;
};

} // namespace qvn::adapters
