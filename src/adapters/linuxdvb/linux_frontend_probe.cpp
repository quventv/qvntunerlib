#include "adapters/linuxdvb/linux_frontend_probe.hpp"

#include <algorithm>
#include <optional>
#include <utility>

#include <spdlog/spdlog.h>

#include "adapters/linuxdvb/frontend_node.hpp"
#include "adapters/linuxdvb/kernel_dvb_codes.hpp"

namespace qvn::adapters::linuxdvb {

namespace {

using application::DeliverySystem;
using application::MeasureKind;
using application::MeasureScale;
using application::MeasureSource;
using application::MeasureUnit;
using application::PassportNotice;
using application::ProbeResult;
using application::ProbeStepKind;

/// @brief Determines whether a system is received from a satellite, whose frequencies the interface counts in kilohertz.
/// @param system The system.
/// @return `true` for a satellite system.
bool is_satellite(DeliverySystem system) noexcept
{
    return system == DeliverySystem::dvb_s || system == DeliverySystem::dvb_s2 || system == DeliverySystem::dvb_s_turbo ||
           system == DeliverySystem::isdb_s || system == DeliverySystem::dss;
}

/// @brief Determines whether a system has a symbol rate.
/// @param system The system.
/// @return `true` for a satellite or cable system.
bool has_symbol_rate(DeliverySystem system) noexcept
{
    return is_satellite(system) || system == DeliverySystem::dvb_c || system == DeliverySystem::dvb_c_annex_b ||
           system == DeliverySystem::dvb_c_annex_c || system == DeliverySystem::dvb_c2 || system == DeliverySystem::isdb_c;
}

/// @brief Determines whether a system selects among pipes of a carrier.
/// @param system The system.
/// @return `true` for a second-generation system.
bool has_pipes(DeliverySystem system) noexcept
{
    return system == DeliverySystem::dvb_t2 || system == DeliverySystem::dvb_s2 || system == DeliverySystem::dvb_c2;
}

/// @brief Determines whether a system is ATSC, which uses vestigial sideband modulations.
/// @param system The system.
/// @return `true` for ATSC and ATSC Mobile/Handheld.
bool is_vestigial(DeliverySystem system) noexcept
{
    return system == DeliverySystem::atsc || system == DeliverySystem::atsc_mh;
}

/// @brief Reads one frontend into a passport, recording each step.
class FrontendReading final {
public:
    /// @brief Starts a reading.
    /// @param session The frontend.
    /// @param passport The passport to fill.
    /// @param ordinal The position of the tuner in the inventory, the only name a log line carries for it.
    FrontendReading(FrontendSession& session, application::DevicePassport& passport, std::size_t ordinal) noexcept
        : session_(session), passport_(passport), ordinal_(ordinal)
    {
    }

    /// @brief Reads the frontend description and the delivery systems.
    void read_description_and_systems()
    {
        const auto info = session_.info();
        record(ProbeStepKind::info, info);
        if (info) {
            info_ = *info;
            passport_.device.model = application::DeviceText(info->name);
        }
        const auto numbers = session_.delivery_systems();
        record(ProbeStepKind::delivery_systems, numbers);
        if (numbers) { add_systems(*numbers); }
    }

    /// @brief Reads which statistics the frontend offers.
    void read_statistics()
    {
        const auto offer = session_.statistics();
        record(ProbeStepKind::statistics, offer);
        if (!offer) { return; }
        const auto before = passport_.measures.size();
        add_strength(offer->signal_strength);
        add_carrier_noise(offer->carrier_noise);
        add_error_bits(offer->error_bits);
        if (passport_.measures.size() == before) {
            passport_.notices.push_back(PassportNotice::statistics_not_reported);
            passport_.steps.back().result = ProbeResult::unsupported;
            SPDLOG_DEBUG("Tuner {} offers no statistic until it locks.", ordinal_);
        }
    }

private:
    template <typename Value>
    void record(ProbeStepKind step, const std::expected<Value, FrontendFault>& read)
    {
        if (read) {
            passport_.steps.push_back({step, ProbeResult::ok, std::nullopt});
            SPDLOG_DEBUG("Probe step {} of tuner {} read what it asked.", application::code_of(step), ordinal_);
            return;
        }
        const auto code = tuner_error_of(read.error());
        passport_.steps.push_back({step, code ? ProbeResult::failed : ProbeResult::unsupported, code});
        if (code) {
            SPDLOG_WARN("Probe step {} of tuner {} failed: {}.", application::code_of(step), ordinal_, application::code_of(*code));
        } else {
            SPDLOG_DEBUG("Probe step {} of tuner {} is not offered.", application::code_of(step), ordinal_);
        }
    }

    void add_systems(const std::vector<std::uint32_t>& numbers)
    {
        for (const auto number : numbers) {
            const auto found = std::ranges::find(kernel_deliveries, number, &KernelDelivery::number);
            if (found == kernel_deliveries.end()) {
                if (std::ranges::find(passport_.notices, PassportNotice::unknown_delivery_system) == passport_.notices.end()) {
                    passport_.notices.push_back(PassportNotice::unknown_delivery_system);
                }
                SPDLOG_DEBUG("Tuner {} lists delivery system {}, which has no name here.", ordinal_, number);
                continue;
            }
            passport_.systems.push_back(describe(found->system));
        }
    }

    [[nodiscard]] application::ReceptionSystem describe(DeliverySystem system) const
    {
        application::ReceptionSystem described{.system = system, .frequency_hertz = std::nullopt, .symbol_rate = std::nullopt,
            .bandwidths_hertz = {}, .modulations = {}, .features = {}};
        if (!info_) { return described; }
        const std::uint64_t unit = is_satellite(system) ? 1000 : 1;
        if (info_->frequency_min != 0 || info_->frequency_max != 0) {
            described.frequency_hertz = application::ValueRange{info_->frequency_min * unit, info_->frequency_max * unit};
        }
        if (has_symbol_rate(system) && (info_->symbol_rate_min != 0 || info_->symbol_rate_max != 0)) {
            described.symbol_rate = application::ValueRange{info_->symbol_rate_min, info_->symbol_rate_max};
        }
        for (const auto& each : kernel_modulations) {
            const bool vestigial = each.modulation == application::Modulation::vsb_8 || each.modulation == application::Modulation::vsb_16;
            if ((info_->caps & each.bit) != 0 && vestigial == is_vestigial(system)) { described.modulations.push_back(each.modulation); }
        }
        if (system == DeliverySystem::dvb_s2 && (info_->caps & can_2g_modulation) != 0) {
            described.modulations.insert(described.modulations.end(), {application::Modulation::psk_8, application::Modulation::apsk_16, application::Modulation::apsk_32});
        }
        if (has_pipes(system)) { described.features.multiple_plp = (info_->caps & can_multistream) != 0; }
        described.features.fec_auto = (info_->caps & can_fec_auto) != 0;
        return described;
    }

    void add_strength(StatisticScale scale)
    {
        if (scale == StatisticScale::decibel) {
            passport_.measures.push_back({MeasureKind::strength, MeasureUnit::dbm, MeasureScale::calibrated, MeasureSource::linux_dtv_stat});
        } else if (scale == StatisticScale::relative) {
            passport_.measures.push_back({MeasureKind::strength, MeasureUnit::raw, MeasureScale::uncalibrated, MeasureSource::linux_dtv_stat});
        }
    }

    void add_carrier_noise(StatisticScale scale)
    {
        if (scale == StatisticScale::decibel) {
            passport_.measures.push_back({MeasureKind::snr, MeasureUnit::db, MeasureScale::calibrated, MeasureSource::linux_dtv_stat});
        } else if (scale == StatisticScale::relative) {
            passport_.measures.push_back({MeasureKind::quality, MeasureUnit::raw, MeasureScale::uncalibrated, MeasureSource::linux_dtv_stat});
        }
    }

    void add_error_bits(StatisticScale scale)
    {
        if (scale == StatisticScale::counter) {
            passport_.measures.push_back({MeasureKind::ber, MeasureUnit::count, MeasureScale::calibrated, MeasureSource::linux_dtv_stat});
        }
    }

    FrontendSession& session_;
    application::DevicePassport& passport_;
    std::size_t ordinal_;
    std::optional<FrontendInfo> info_;
};

} // namespace

std::expected<application::DevicePassport, application::TunerError> LinuxFrontendProbe::probe(
    const application::TunerDevice& device, std::size_t ordinal) const
{
    const auto node = FrontendNode::parse(device.name);
    if (!node) {
        SPDLOG_WARN("Tuner {} is not a Linux DVB frontend.", ordinal);
        return std::unexpected(application::TunerError::failed);
    }
    SPDLOG_INFO("Probing tuner {}.", ordinal);
    auto session = opener_.open(node->adapter, node->frontend);
    if (!session) {
        const auto error = tuner_error_of(session.error()).value_or(application::TunerError::failed);
        SPDLOG_WARN("Tuner {} could not be opened: {}.", ordinal, application::code_of(error));
        return std::unexpected(error);
    }
    application::DevicePassport passport{.platform = application::PassportPlatform::linux_dvb,
        .device = {.ordinal = ordinal, .vendor_id = device.vendor_id, .product_id = device.product_id,
            .model = application::DeviceText(""), .driver = {}},
        .systems = {}, .measures = {}, .tuner_group = std::nullopt, .steps = {}, .notices = {}, .trial = std::nullopt};
    passport.steps.push_back({ProbeStepKind::open, ProbeResult::ok, std::nullopt});
    FrontendReading reading(**session, passport, ordinal);
    reading.read_description_and_systems();
    reading.read_statistics();
    SPDLOG_INFO("Probed tuner {}: {} systems, {} measures.", ordinal, passport.systems.size(), passport.measures.size());
    return passport;
}

} // namespace qvn::adapters::linuxdvb
