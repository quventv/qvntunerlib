#include "adapters/linuxdvb/kernel_frontend.hpp"

#include <algorithm>
#include <array>
#include <string_view>

#include <linux/dvb/frontend.h>

#include "adapters/linuxdvb/kernel_dvb_codes.hpp"

namespace qvn::adapters::linuxdvb {

// The portable tables repeat values of the kernel header; a build against a header that moved them stops here.
static_assert(kernel_deliveries[0].number == SYS_DVBC_ANNEX_A && kernel_deliveries[1].number == SYS_DVBC_ANNEX_B &&
              kernel_deliveries[2].number == SYS_DVBT && kernel_deliveries[3].number == SYS_DSS && kernel_deliveries[4].number == SYS_DVBS &&
              kernel_deliveries[5].number == SYS_DVBS2 && kernel_deliveries[6].number == SYS_DVBH && kernel_deliveries[7].number == SYS_ISDBT &&
              kernel_deliveries[8].number == SYS_ISDBS && kernel_deliveries[9].number == SYS_ISDBC && kernel_deliveries[10].number == SYS_ATSC &&
              kernel_deliveries[11].number == SYS_ATSCMH && kernel_deliveries[12].number == SYS_DTMB && kernel_deliveries[13].number == SYS_CMMB &&
              kernel_deliveries[14].number == SYS_DAB && kernel_deliveries[15].number == SYS_DVBT2 && kernel_deliveries[16].number == SYS_TURBO &&
              kernel_deliveries[17].number == SYS_DVBC_ANNEX_C && kernel_deliveries[18].number == SYS_DVBC2);
static_assert(kernel_modulations[0].bit == FE_CAN_QPSK && kernel_modulations[1].bit == FE_CAN_QAM_16 && kernel_modulations[2].bit == FE_CAN_QAM_32 &&
              kernel_modulations[3].bit == FE_CAN_QAM_64 && kernel_modulations[4].bit == FE_CAN_QAM_128 &&
              kernel_modulations[5].bit == FE_CAN_QAM_256 && kernel_modulations[6].bit == FE_CAN_8VSB && kernel_modulations[7].bit == FE_CAN_16VSB);
static_assert(can_fec_auto == FE_CAN_FEC_AUTO && can_multistream == FE_CAN_MULTISTREAM);
static_assert(static_cast<unsigned>(StatisticScale::not_available) == FE_SCALE_NOT_AVAILABLE &&
              static_cast<unsigned>(StatisticScale::decibel) == FE_SCALE_DECIBEL && static_cast<unsigned>(StatisticScale::relative) == FE_SCALE_RELATIVE &&
              static_cast<unsigned>(StatisticScale::counter) == FE_SCALE_COUNTER);

namespace {

/// @brief Reads the scale a statistic property reports.
/// @param property The property after `FE_GET_PROPERTY`.
/// @return The scale of the first measure, or `not_available` when none is reported or the kernel gave an unknown scale.
StatisticScale scale_of(const dtv_property& property) noexcept
{
    if (property.u.st.len == 0) { return StatisticScale::not_available; }
    switch (property.u.st.stat[0].scale) {
    case FE_SCALE_DECIBEL: return StatisticScale::decibel;
    case FE_SCALE_RELATIVE: return StatisticScale::relative;
    case FE_SCALE_COUNTER: return StatisticScale::counter;
    default: return StatisticScale::not_available;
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
