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

/// @brief Joins the multithreaded apartment for its lifetime unless the thread already has one.
class ComApartment final {
public:
    ComApartment() noexcept : result_(CoInitializeEx(nullptr, COINIT_MULTITHREADED)) {}
    ~ComApartment()
    {
        if (SUCCEEDED(result_)) { CoUninitialize(); }
    }
    ComApartment(const ComApartment&) = delete;
    ComApartment& operator=(const ComApartment&) = delete;

    /// @brief Tells whether COM is usable on this thread.
    [[nodiscard]] bool usable() const noexcept { return SUCCEEDED(result_) || result_ == RPC_E_CHANGED_MODE; }
    /// @brief Gets what the system answered.
    [[nodiscard]] HRESULT result() const noexcept { return result_; }

private:
    HRESULT result_;
};

constexpr ULONG max_nodes = 32;
/// @brief The pins a control node is asked for: the first input pin and the first output pin of the filter.
constexpr ULONG first_input_pin = 0;
constexpr ULONG first_output_pin = 1;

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
        if (FAILED(topology.GetControlNode(first_input_pin, first_output_pin, types[at], &node))) { ++result.unreadable_nodes; continue; }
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
    const ComApartment apartment;
    if (!apartment.usable()) { return failed_at(BdaTopologyStep::initialize_com, apartment.result()); }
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
