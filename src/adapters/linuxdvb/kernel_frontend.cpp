#include "adapters/linuxdvb/kernel_frontend.hpp"

#include <algorithm>
#include <array>
#include <string_view>

#include <sys/ioctl.h>

#include <linux/dvb/frontend.h>

#include "adapters/linuxdvb/kernel_dvb_codes.hpp"

namespace qvn::adapters::linuxdvb {

namespace {

/// @brief Reads the scale a statistic property reports.
/// @param property The property after `FE_GET_PROPERTY`.
/// @return The scale of the first measure, `not_available` when none is reported, or `unrecognised` when the kernel gave a scale this
/// build does not know.
StatisticScale scale_of(const dtv_property& property) noexcept
{
    // An unsupported statistic has a negative result.
    if (property.result < 0 || property.u.st.len == 0) { return StatisticScale::not_available; }
    switch (property.u.st.stat[0].scale) {
    case FE_SCALE_DECIBEL: return StatisticScale::decibel;
    case FE_SCALE_RELATIVE: return StatisticScale::relative;
    case FE_SCALE_COUNTER: return StatisticScale::counter;
    case FE_SCALE_NOT_AVAILABLE: return StatisticScale::not_available;
    default: return StatisticScale::unrecognised;
    }
}

} // namespace

std::expected<FrontendInfo, FrontendFault> KernelFrontendSession::info()
{
    dvb_frontend_info raw{};
    if (const int result = calls_.control(descriptor_, FE_GET_INFO, &raw); result < 0) { return std::unexpected(KernelError(result).fault()); }
    const std::string_view name(raw.name, sizeof raw.name);
    return FrontendInfo{.name = std::string(name.substr(0, name.find('\0'))), .frequency_min = raw.frequency_min,
        .frequency_max = raw.frequency_max, .symbol_rate_min = raw.symbol_rate_min, .symbol_rate_max = raw.symbol_rate_max,
        .caps = static_cast<std::uint32_t>(raw.caps)};
}

std::expected<std::vector<std::uint32_t>, FrontendFault> KernelFrontendSession::delivery_systems()
{
    dtv_property property{};
    property.cmd = DTV_ENUM_DELSYS;
    dtv_properties request{.num = 1, .props = &property};
    if (const int result = calls_.control(descriptor_, FE_GET_PROPERTY, &request); result < 0) { return std::unexpected(KernelError(result).fault()); }
    // The call succeeds; each property carries its own result.
    if (property.result < 0) { return std::unexpected(KernelError(property.result).fault()); }
    const auto count = std::min<std::size_t>(property.u.buffer.len, sizeof property.u.buffer.data);
    return std::vector<std::uint32_t>(property.u.buffer.data, property.u.buffer.data + count);
}

std::expected<StatisticsOffer, FrontendFault> KernelFrontendSession::statistics()
{
    std::array<dtv_property, 3> properties{};
    properties[0].cmd = DTV_STAT_SIGNAL_STRENGTH;
    properties[1].cmd = DTV_STAT_CNR;
    properties[2].cmd = DTV_STAT_PRE_ERROR_BIT_COUNT;
    dtv_properties request{.num = static_cast<__u32>(properties.size()), .props = properties.data()};
    if (const int result = calls_.control(descriptor_, FE_GET_PROPERTY, &request); result < 0) { return std::unexpected(KernelError(result).fault()); }
    return StatisticsOffer{.signal_strength = scale_of(properties[0]), .carrier_noise = scale_of(properties[1]), .error_bits = scale_of(properties[2])};
}

std::expected<std::unique_ptr<FrontendSession>, FrontendFault> KernelFrontendOpener::open(std::size_t adapter, std::size_t frontend) const
{
    const int descriptor = calls_.open_frontend(adapter, frontend);
    if (descriptor < 0) { return std::unexpected(KernelError(descriptor).fault()); }
    return std::make_unique<KernelFrontendSession>(calls_, descriptor);
}

} // namespace qvn::adapters::linuxdvb
