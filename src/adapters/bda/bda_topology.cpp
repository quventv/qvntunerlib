#include "adapters/bda/bda_topology.hpp"

#include <array>
#include <cstdint>
#include <expected>
#include <string>
#include <string_view>

#include <windows.h>
#if defined(_MSC_VER)
#pragma warning(push)
// Justification: the SDK header combines enumerations of different types, which C5054 refuses under /WX.
#pragma warning(disable : 5054)
#endif
#include <dshow.h>
#include <bdaiface.h>
#if defined(_MSC_VER)
#pragma warning(pop)
#endif
#include <wrl/client.h>

#include "adapters/bda/bda_device_path.hpp"

namespace qvn::adapters {
namespace {

using Microsoft::WRL::ComPtr;

constexpr ULONG max_nodes = 32;

/// @brief Names a failure at a step.
/// @param step The step.
/// @param result The result code of the call.
/// @return The error, ready to be returned.
std::unexpected<BdaTopologyError> failed_at(BdaTopologyStep step, HRESULT result)
{
    return std::unexpected(BdaTopologyError{step, static_cast<std::int32_t>(result)});
}

/// @brief Binds the filter a device path names.
/// @param path The device path in UTF-8.
/// @return The filter, or the step that failed.
std::expected<ComPtr<IBaseFilter>, BdaTopologyError> bound_filter(std::string_view path)
{
    const std::wstring name = BdaDevicePath().display_name(path);
    if (name.empty()) { return failed_at(BdaTopologyStep::display_name, E_INVALIDARG); }
    ComPtr<IBindCtx> context;
    if (const HRESULT result = CreateBindCtx(0, &context); FAILED(result)) { return failed_at(BdaTopologyStep::bind_context, result); }
    ULONG eaten = 0;
    ComPtr<IMoniker> moniker;
    if (const HRESULT result = MkParseDisplayName(context.Get(), name.c_str(), &eaten, &moniker); FAILED(result)) {
        return failed_at(BdaTopologyStep::parse_name, result);
    }
    ComPtr<IBaseFilter> filter;
    if (const HRESULT result = moniker->BindToObject(context.Get(), nullptr, IID_PPV_ARGS(&filter)); FAILED(result)) {
        return failed_at(BdaTopologyStep::bind_filter, result);
    }
    return filter;
}

/// @brief Counts what the control nodes of a filter are.
/// @param topology The topology interface of the filter.
/// @param types The node types it listed.
/// @param count How many of them are set.
/// @return What the nodes say.
BdaTopology counted(IBDA_Topology& topology, const std::array<ULONG, max_nodes>& types, ULONG count)
{
    BdaTopology result;
    for (ULONG at = 0; at < count && at < max_nodes; ++at) {
        ComPtr<IUnknown> node;
        if (FAILED(topology.GetControlNode(0, 1, types[at], &node))) { ++result.unreadable_nodes; continue; }
        ComPtr<IBDA_DigitalDemodulator> demodulator;
        if (SUCCEEDED(node.As(&demodulator))) { ++result.demodulator_nodes; }
        ComPtr<IBDA_SignalStatistics> statistics;
        if (SUCCEEDED(node.As(&statistics))) { result.signal_statistics = true; }
    }
    return result;
}

} // namespace

std::expected<BdaTopology, BdaTopologyError> BdaTopologyReader::read(std::string_view path) const
{
    const auto filter = bound_filter(path);
    if (!filter) { return std::unexpected(filter.error()); }
    ComPtr<IBDA_Topology> topology;
    if (const HRESULT result = filter->As(&topology); FAILED(result)) { return failed_at(BdaTopologyStep::topology_interface, result); }
    std::array<ULONG, max_nodes> types{};
    ULONG count = 0;
    if (const HRESULT result = topology->GetNodeTypes(&count, max_nodes, types.data()); FAILED(result)) {
        return failed_at(BdaTopologyStep::node_types, result);
    }
    return counted(*topology.Get(), types, count);
}
} // namespace qvn::adapters
