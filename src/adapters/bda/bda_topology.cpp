#include "adapters/bda/bda_topology.hpp"

#include <array>
#include <string>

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

namespace qvn::adapters {
namespace {

using Microsoft::WRL::ComPtr;

constexpr ULONG max_nodes = 32;

/// @brief Converts UTF-8 to the wide text a moniker parser takes.
/// @param text The UTF-8 text.
/// @return The wide text, empty when the conversion fails.
std::wstring widen(std::string_view text)
{
    if (text.empty()) { return {}; }
    const int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), nullptr, 0);
    if (length <= 0) { return {}; }
    std::wstring wide(static_cast<std::size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), wide.data(), length);
    return wide;
}

} // namespace

std::optional<BdaTopology> BdaTopologyReader::read(std::string_view path) const
{
    const std::wstring name = widen(path);
    if (name.empty()) { return std::nullopt; }
    ComPtr<IBindCtx> context;
    if (FAILED(CreateBindCtx(0, &context))) { return std::nullopt; }
    ULONG eaten = 0;
    ComPtr<IMoniker> moniker;
    if (FAILED(MkParseDisplayName(context.Get(), name.c_str(), &eaten, &moniker))) { return std::nullopt; }
    ComPtr<IBaseFilter> filter;
    if (FAILED(moniker->BindToObject(context.Get(), nullptr, IID_PPV_ARGS(&filter)))) { return std::nullopt; }
    ComPtr<IBDA_Topology> topology;
    if (FAILED(filter.As(&topology))) { return std::nullopt; }
    std::array<ULONG, max_nodes> types{};
    ULONG count = 0;
    if (FAILED(topology->GetNodeTypes(&count, max_nodes, types.data()))) { return std::nullopt; }
    BdaTopology result;
    for (ULONG at = 0; at < count && at < max_nodes; ++at) {
        ComPtr<IUnknown> node;
        if (FAILED(topology->GetControlNode(0, 1, types[at], &node))) { continue; }
        ComPtr<IBDA_DigitalDemodulator> demodulator;
        if (SUCCEEDED(node.As(&demodulator))) { ++result.demodulator_nodes; }
        ComPtr<IBDA_SignalStatistics> statistics;
        if (SUCCEEDED(node.As(&statistics))) { result.signal_statistics = true; }
    }
    return result;
}

} // namespace qvn::adapters
