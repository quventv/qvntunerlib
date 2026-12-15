#include "adapters/linuxdvb/linux_frontend_probe.hpp"

#include <algorithm>
#include <array>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

#include "adapters/linuxdvb/frontend_node.hpp"
#include "adapters/linuxdvb/kernel_dvb_codes.hpp"

namespace qvn::adapters::linuxdvb {

namespace {

/// @brief The site the lines of the probe name.
constexpr std::string_view site = "linuxdvb.probe";

using application::DeliverySystem;
using application::Diagnostics;
using application::MeasureKind;
using application::MeasureScale;
using application::MeasureSource;
using application::MeasureUnit;
using application::PassportNotice;
using application::ProbeResult;
using application::ProbeStepKind;

using application::FrequencyUnit;
using application::Measure;
using application::traits_of;

/// @brief Makes the measure a strength statistic of a scale stands for.
/// @param scale The scale the frontend reports.
/// @return The measure, or nothing where the scale gives none.
std::optional<Measure> strength_of(StatisticScale scale)
{
    switch (scale) {
    case StatisticScale::decibel: return Measure{MeasureKind::strength, MeasureUnit::dbm, MeasureScale::calibrated, MeasureSource::linux_dtv_stat};
    case StatisticScale::relative: return Measure{MeasureKind::strength, MeasureUnit::raw, MeasureScale::uncalibrated, MeasureSource::linux_dtv_stat};
    case StatisticScale::not_available:
    case StatisticScale::unrecognised:
    case StatisticScale::counter: return std::nullopt;
    }
    std::unreachable();
}

/// @brief Makes the measure a carrier to noise statistic of a scale stands for.
/// @param scale The scale the frontend reports.
/// @return The measure, or nothing where the scale gives none.
std::optional<Measure> carrier_noise_of(StatisticScale scale)
{
    switch (scale) {
    case StatisticScale::decibel: return Measure{MeasureKind::snr, MeasureUnit::db, MeasureScale::calibrated, MeasureSource::linux_dtv_stat};
    case StatisticScale::relative: return Measure{MeasureKind::quality, MeasureUnit::raw, MeasureScale::uncalibrated, MeasureSource::linux_dtv_stat};
    case StatisticScale::not_available:
    case StatisticScale::unrecognised:
    case StatisticScale::counter: return std::nullopt;
    }
    std::unreachable();
}

/// @brief Makes the measure an error bit statistic of a scale stands for.
/// @param scale The scale the frontend reports.
/// @return The measure, or nothing where the scale gives none.
std::optional<Measure> error_bits_of(StatisticScale scale)
{
    switch (scale) {
    case StatisticScale::counter: return Measure{MeasureKind::ber, MeasureUnit::count, MeasureScale::calibrated, MeasureSource::linux_dtv_stat};
    case StatisticScale::not_available:
    case StatisticScale::unrecognised:
    case StatisticScale::decibel:
    case StatisticScale::relative: return std::nullopt;
    }
    std::unreachable();
}

/// @brief Makes the measures a frontend offers.
/// @param offer The scales of its statistics.
/// @return The measures, in the order strength, carrier to noise, error bits.
std::vector<Measure> measures_of(const StatisticsOffer& offer)
{
    std::vector<Measure> measures;
    for (const auto& each : {strength_of(offer.signal_strength), carrier_noise_of(offer.carrier_noise), error_bits_of(offer.error_bits)}) {
        if (each.has_value()) { measures.push_back(*each); }
    }
    return measures;
}

/// @brief Tells whether any statistic is offered in a scale this build does not know.
/// @param offer The scales of the statistics.
/// @return `true` when one is `unrecognised`.
bool has_unrecognised_scale(const StatisticsOffer& offer) noexcept
{
    return std::ranges::any_of(std::array{offer.signal_strength, offer.carrier_noise, offer.error_bits},
        [](StatisticScale scale) { return scale == StatisticScale::unrecognised; });
}

/// @brief Reads one frontend into a passport, recording each step.
class FrontendReading final {
public:
    /// @brief Starts a reading.
    /// @param session The frontend.
    /// @param passport The passport to fill.
    /// @param ordinal The position of the tuner in the inventory, the only name a log line carries for it.
    /// @param diagnostics Takes the lines the reading writes.
    FrontendReading(FrontendSession& session, application::DevicePassport& passport, std::size_t ordinal, Diagnostics& diagnostics) noexcept
        : session_(session), passport_(passport), ordinal_(ordinal), diagnostics_(diagnostics)
    {
    }

    /// @brief Reads the frontend description and the delivery systems.
    void read_description_and_systems()
    {
        const auto info = session_.info();
        record(ProbeStepKind::info, info ? std::nullopt : std::optional(info.error()));
        if (info) {
            info_ = *info;
            passport_.device.model = application::DeviceText(info->name);
        }
        const auto numbers = session_.delivery_systems();
        record(ProbeStepKind::delivery_systems, numbers ? std::nullopt : std::optional(numbers.error()));
        if (numbers) { add_systems(*numbers); }
    }

    /// @brief Reads which statistics the frontend offers.
    void read_statistics()
    {
        const auto offer = session_.statistics();
        const auto measures = offer ? measures_of(*offer) : std::vector<Measure>{};
        const bool none_offered = offer && measures.empty();
        record(ProbeStepKind::statistics, offer ? std::nullopt : std::optional(offer.error()), none_offered ? ProbeResult::unsupported : ProbeResult::ok);
        passport_.measures.insert(passport_.measures.end(), measures.begin(), measures.end());
        if (none_offered) {
            passport_.notices.push_back(PassportNotice::statistics_not_reported);
            diagnostics_.debug(site, "Tuner {} offers no statistic until it locks.", ordinal_);
        }
        if (offer && has_unrecognised_scale(*offer)) {
            passport_.notices.push_back(PassportNotice::statistic_scale_unknown);
            diagnostics_.warning(site, "Tuner {} reports a statistic in a scale this build does not know.", ordinal_);
        }
    }

private:
    /// @brief Records the outcome of a step.
    /// @param step The step.
    /// @param failure Why the frontend answered nothing, or nothing when it read what was asked.
    /// @param success How a step that read is recorded; unsupported where it read nothing of use.
    void record(ProbeStepKind step, std::optional<FrontendFault> failure, ProbeResult success = ProbeResult::ok)
    {
        if (!failure.has_value()) {
            passport_.steps.push_back({step, success, std::nullopt});
            diagnostics_.debug(site, "Probe step {} of tuner {} read what it asked.", application::code_of(step), ordinal_);
            return;
        }
        const auto code = tuner_error_of(*failure);
        passport_.steps.push_back({step, code ? ProbeResult::failed : ProbeResult::unsupported, code});
        if (code) {
            diagnostics_.warning(site, "Probe step {} of tuner {} failed: {}.", application::code_of(step), ordinal_, application::code_of(*code));
        } else {
            diagnostics_.debug(site, "Probe step {} of tuner {} is not offered.", application::code_of(step), ordinal_);
        }
    }

    /// @brief Adds the delivery systems a frontend lists, once the ones this build names are described.
    /// @param numbers The delivery system numbers of the kernel header; an unknown one is noted once on the passport.
    void add_systems(const std::vector<std::uint32_t>& numbers)
    {
        for (const auto number : numbers) {
            const auto found = std::ranges::find(kernel_deliveries, number, &KernelDelivery::number);
            if (found == kernel_deliveries.end()) {
                if (std::ranges::find(passport_.notices, PassportNotice::unknown_delivery_system) == passport_.notices.end()) {
                    passport_.notices.push_back(PassportNotice::unknown_delivery_system);
                }
                diagnostics_.debug(site, "Tuner {} lists delivery system {}, which has no name here.", ordinal_, number);
                continue;
            }
            passport_.systems.push_back(describe(found->system));
        }
    }

    /// @brief Describes what the frontend receives in one delivery system.
    /// @param system The delivery system.
    /// @return The ranges, modulations and features the frontend description gives; only the system when it was not read.
    [[nodiscard]] application::ReceptionSystem describe(DeliverySystem system) const
    {
        application::ReceptionSystem described{.system = system, .frequency_hertz = std::nullopt, .symbol_rate = std::nullopt,
            .bandwidths_hertz = {}, .modulations = {}, .features = {}};
        if (!info_) { return described; }
        const auto& traits = traits_of(system);
        described.frequency_hertz = frequencies_of(traits);
        described.symbol_rate = symbol_rates_of(traits);
        described.modulations = modulations_of(traits);
        described.features = features_of(traits);
        return described;
    }

    /// @brief Reads the frequency range of the frontend in hertz.
    /// @param traits The traits of the delivery system, which name the unit the kernel reports.
    /// @return The range, or nothing when the frontend reports none.
    [[nodiscard]] std::optional<application::ValueRange> frequencies_of(const application::DeliveryTraits& traits) const
    {
        if (info_->frequency_min == 0 && info_->frequency_max == 0) { return std::nullopt; }
        const std::uint64_t unit = traits.frequency_unit == FrequencyUnit::kilohertz ? 1000 : 1;
        return application::ValueRange{info_->frequency_min * unit, info_->frequency_max * unit};
    }

    /// @brief Reads the symbol rate range of the frontend.
    /// @param traits The traits of the delivery system.
    /// @return The range, or nothing when the system has no symbol rate or the frontend reports none.
    [[nodiscard]] std::optional<application::ValueRange> symbol_rates_of(const application::DeliveryTraits& traits) const
    {
        if (!traits.symbol_rate || (info_->symbol_rate_min == 0 && info_->symbol_rate_max == 0)) { return std::nullopt; }
        return application::ValueRange{info_->symbol_rate_min, info_->symbol_rate_max};
    }

    /// @brief Lists the modulations the capabilities of the frontend allow in a delivery system.
    /// @param traits The traits of the delivery system.
    /// @return The modulations, vestigial ones only for a system that uses them.
    [[nodiscard]] std::vector<application::Modulation> modulations_of(const application::DeliveryTraits& traits) const
    {
        std::vector<application::Modulation> modulations;
        for (const auto& each : kernel_modulations) {
            const bool vestigial = each.modulation == application::Modulation::vsb_8 || each.modulation == application::Modulation::vsb_16;
            if ((info_->caps & each.bit) != 0 && vestigial == traits.vestigial) { modulations.push_back(each.modulation); }
        }
        if (traits.system == DeliverySystem::dvb_s2 && (info_->caps & can_2g_modulation) != 0) {
            modulations.insert(modulations.end(), {application::Modulation::psk_8, application::Modulation::apsk_16, application::Modulation::apsk_32});
        }
        return modulations;
    }

    /// @brief Reads the optional features the capabilities of the frontend give a delivery system.
    /// @param traits The traits of the delivery system.
    /// @return The features.
    [[nodiscard]] application::SystemFeatures features_of(const application::DeliveryTraits& traits) const
    {
        application::SystemFeatures features{};
        if (traits.pipes) { features.multiple_plp = (info_->caps & can_multistream) != 0; }
        features.fec_auto = (info_->caps & can_fec_auto) != 0;
        return features;
    }

    FrontendSession& session_;
    application::DevicePassport& passport_;
    std::size_t ordinal_;
    std::optional<FrontendInfo> info_;
    Diagnostics& diagnostics_;
};

} // namespace

std::expected<application::DevicePassport, application::TunerError> LinuxFrontendProbe::probe(
    const application::TunerDevice& device, std::size_t ordinal) const
{
    const auto node = FrontendNode::parse(device.name);
    if (!node) {
        diagnostics_.warning(site, "Tuner {} is not a Linux DVB frontend.", ordinal);
        return std::unexpected(application::TunerError::failed);
    }
    diagnostics_.info(site, "Probing tuner {}.", ordinal);
    auto session = opener_.open(node->adapter, node->frontend);
    if (!session) {
        const auto error = tuner_error_of(session.error()).value_or(application::TunerError::failed);
        diagnostics_.warning(site, "Tuner {} could not be opened: {}.", ordinal, application::code_of(error));
        return std::unexpected(error);
    }
    application::DevicePassport passport{.platform = application::PassportPlatform::linux_dvb,
        .device = {.ordinal = ordinal, .vendor_id = device.vendor_id, .product_id = device.product_id,
            .model = application::DeviceText(""), .driver = {}},
        .systems = {}, .measures = {}, .tuner_group = std::nullopt, .steps = {}, .notices = {}, .trial = std::nullopt};
    passport.steps.push_back({ProbeStepKind::open, ProbeResult::ok, std::nullopt});
    FrontendReading reading(**session, passport, ordinal, diagnostics_);
    reading.read_description_and_systems();
    reading.read_statistics();
    diagnostics_.info(site, "Probed tuner {}: {} systems, {} measures.", ordinal, passport.systems.size(), passport.measures.size());
    return passport;
}

} // namespace qvn::adapters::linuxdvb
