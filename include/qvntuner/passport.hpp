#pragma once

/// @file
/// @brief Defines the passport of a device: what a probe read of it.

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "qvntuner/devices.hpp"
#include "qvntuner/error.hpp"

namespace qvntuner {

/// @brief Names the system a passport was read on.
enum class PassportPlatform {
    /// @brief Windows, through BDA.
    windows,
    /// @brief Linux, through the DVB frontend.
    linux_dvb,
    /// @brief macOS, through the hosted USB driver.
    macos,
    /// @brief A network tuner.
    network,
};

/// @brief Gets the code of a platform in the passport document.
/// @param platform The platform.
/// @return The code, with static storage; `unknown` for a value this version does not name.
[[nodiscard]] constexpr std::string_view code_of(PassportPlatform platform) noexcept
{
    switch (platform) {
    case PassportPlatform::windows: return "windows";
    case PassportPlatform::linux_dvb: return "linux";
    case PassportPlatform::macos: return "macos";
    case PassportPlatform::network: return "network";
    }
    return "unknown";
}

/// @brief Names a delivery system as the device inventory spells it.
enum class DeliverySystem {
    /// @brief DVB-S.
    dvb_s,
    /// @brief DVB-S2.
    dvb_s2,
    /// @brief DVB-S Turbo.
    dvb_s_turbo,
    /// @brief DVB-T.
    dvb_t,
    /// @brief DVB-T2.
    dvb_t2,
    /// @brief DVB-C annex A.
    dvb_c,
    /// @brief DVB-C annex B.
    dvb_c_annex_b,
    /// @brief DVB-C annex C.
    dvb_c_annex_c,
    /// @brief DVB-C2.
    dvb_c2,
    /// @brief DVB-H.
    dvb_h,
    /// @brief ISDB-S.
    isdb_s,
    /// @brief ISDB-T.
    isdb_t,
    /// @brief ISDB-C.
    isdb_c,
    /// @brief ATSC.
    atsc,
    /// @brief ATSC Mobile/Handheld.
    atsc_mh,
    /// @brief DTMB.
    dtmb,
    /// @brief CMMB.
    cmmb,
    /// @brief DAB.
    dab,
    /// @brief DSS.
    dss,
};

/// @brief Gets the name of a delivery system.
/// @param system The system.
/// @return The name the device inventory and the passport document use, with static storage; `unknown` for a value this
/// version does not name.
[[nodiscard]] constexpr std::string_view code_of(DeliverySystem system) noexcept
{
    switch (system) {
    case DeliverySystem::dvb_s: return "DVB-S";
    case DeliverySystem::dvb_s2: return "DVB-S2";
    case DeliverySystem::dvb_s_turbo: return "DVB-S-Turbo";
    case DeliverySystem::dvb_t: return "DVB-T";
    case DeliverySystem::dvb_t2: return "DVB-T2";
    case DeliverySystem::dvb_c: return "DVB-C";
    case DeliverySystem::dvb_c_annex_b: return "DVB-C/B";
    case DeliverySystem::dvb_c_annex_c: return "DVB-C/C";
    case DeliverySystem::dvb_c2: return "DVB-C2";
    case DeliverySystem::dvb_h: return "DVB-H";
    case DeliverySystem::isdb_s: return "ISDB-S";
    case DeliverySystem::isdb_t: return "ISDB-T";
    case DeliverySystem::isdb_c: return "ISDB-C";
    case DeliverySystem::atsc: return "ATSC";
    case DeliverySystem::atsc_mh: return "ATSC-MH";
    case DeliverySystem::dtmb: return "DTMB";
    case DeliverySystem::cmmb: return "CMMB";
    case DeliverySystem::dab: return "DAB";
    case DeliverySystem::dss: return "DSS";
    }
    return "unknown";
}

/// @brief Names a modulation a frontend is stated to receive.
enum class Modulation {
    /// @brief QPSK.
    qpsk,
    /// @brief 16-QAM.
    qam_16,
    /// @brief 32-QAM.
    qam_32,
    /// @brief 64-QAM.
    qam_64,
    /// @brief 128-QAM.
    qam_128,
    /// @brief 256-QAM.
    qam_256,
    /// @brief 8-VSB.
    vsb_8,
    /// @brief 16-VSB.
    vsb_16,
    /// @brief 8PSK.
    psk_8,
    /// @brief 16APSK.
    apsk_16,
    /// @brief 32APSK.
    apsk_32,
};

/// @brief Gets the name of a modulation.
/// @param modulation The modulation.
/// @return The name the passport document uses, with static storage; `unknown` for a value this version does not name.
[[nodiscard]] constexpr std::string_view code_of(Modulation modulation) noexcept
{
    switch (modulation) {
    case Modulation::qpsk: return "QPSK";
    case Modulation::qam_16: return "16-QAM";
    case Modulation::qam_32: return "32-QAM";
    case Modulation::qam_64: return "64-QAM";
    case Modulation::qam_128: return "128-QAM";
    case Modulation::qam_256: return "256-QAM";
    case Modulation::vsb_8: return "8-VSB";
    case Modulation::vsb_16: return "16-VSB";
    case Modulation::psk_8: return "8PSK";
    case Modulation::apsk_16: return "16APSK";
    case Modulation::apsk_32: return "32APSK";
    }
    return "unknown";
}

/// @brief Names what a measurement reports.
enum class MeasureKind {
    /// @brief The strength of the signal.
    strength,
    /// @brief The quality of the signal.
    quality,
    /// @brief The signal to noise ratio.
    snr,
    /// @brief The bit error ratio.
    ber,
};

/// @brief Gets the code of a measurement kind in the passport document.
/// @param kind The kind.
/// @return The code, with static storage; `unknown` for a value this version does not name.
[[nodiscard]] constexpr std::string_view code_of(MeasureKind kind) noexcept
{
    switch (kind) {
    case MeasureKind::strength: return "strength";
    case MeasureKind::quality: return "quality";
    case MeasureKind::snr: return "snr";
    case MeasureKind::ber: return "ber";
    }
    return "unknown";
}

/// @brief Names the unit a measurement is read in.
enum class MeasureUnit {
    /// @brief Decibel milliwatts.
    dbm,
    /// @brief Decibels.
    db,
    /// @brief A percentage of the driver's own scale.
    percent,
    /// @brief A raw driver value with no stated unit.
    raw,
    /// @brief A count.
    count,
};

/// @brief Gets the code of a measurement unit in the passport document.
/// @param unit The unit.
/// @return The code, with static storage; `unknown` for a value this version does not name.
[[nodiscard]] constexpr std::string_view code_of(MeasureUnit unit) noexcept
{
    switch (unit) {
    case MeasureUnit::dbm: return "dBm";
    case MeasureUnit::db: return "dB";
    case MeasureUnit::percent: return "percent";
    case MeasureUnit::raw: return "raw";
    case MeasureUnit::count: return "count";
    }
    return "unknown";
}

/// @brief Names how far a measurement can be trusted as a physical quantity.
enum class MeasureScale {
    /// @brief The driver states the scale and the unit is physical.
    calibrated,
    /// @brief The value moves with the signal but its scale is not known.
    uncalibrated,
    /// @brief Nothing is known of the scale.
    unknown,
};

/// @brief Gets the code of a measurement scale in the passport document.
/// @param scale The scale.
/// @return The code, with static storage; `unknown` for a value this version does not name.
[[nodiscard]] constexpr std::string_view code_of(MeasureScale scale) noexcept
{
    switch (scale) {
    case MeasureScale::calibrated: return "calibrated";
    case MeasureScale::uncalibrated: return "uncalibrated";
    case MeasureScale::unknown: return "unknown";
    }
    return "unknown";
}

/// @brief Names where a measurement is read from.
enum class MeasureSource {
    /// @brief A property set of the maker, through BDA.
    bda_vendor,
    /// @brief The standard BDA signal statistics.
    bda_standard,
    /// @brief The statistics of the Linux DVB frontend.
    linux_dtv_stat,
    /// @brief The socket of the hosted USB driver.
    usb_socket,
    /// @brief The reception report of a SAT>IP server.
    sat_ip,
};

/// @brief Gets the code of a measurement source in the passport document.
/// @param source The source.
/// @return The code, with static storage; `unknown` for a value this version does not name.
[[nodiscard]] constexpr std::string_view code_of(MeasureSource source) noexcept
{
    switch (source) {
    case MeasureSource::bda_vendor: return "bda-vendor";
    case MeasureSource::bda_standard: return "bda-standard";
    case MeasureSource::linux_dtv_stat: return "linux-dtv-stat";
    case MeasureSource::usb_socket: return "usb-socket";
    case MeasureSource::sat_ip: return "sat-ip";
    }
    return "unknown";
}

/// @brief Names a step of a probe.
enum class ProbeStepKind {
    /// @brief Opening the device without taking it.
    open,
    /// @brief Reading the frontend description.
    info,
    /// @brief Reading the delivery systems.
    delivery_systems,
    /// @brief Reading which statistics the frontend offers.
    statistics,
    /// @brief Reading the topology of the tuner nodes.
    topology,
    /// @brief Reading the driver package of the device and the receiver its filters stand on.
    driver,
    /// @brief Looking the model up in the registry of the makers.
    vendor_registry,
    /// @brief Tuning a carrier to see the device lock.
    trial,
};

/// @brief Gets the code of a probe step in the passport document.
/// @param step The step.
/// @return The code, with static storage; `unknown` for a value this version does not name.
[[nodiscard]] constexpr std::string_view code_of(ProbeStepKind step) noexcept
{
    switch (step) {
    case ProbeStepKind::open: return "open";
    case ProbeStepKind::info: return "info";
    case ProbeStepKind::delivery_systems: return "delivery-systems";
    case ProbeStepKind::statistics: return "statistics";
    case ProbeStepKind::topology: return "topology";
    case ProbeStepKind::driver: return "driver";
    case ProbeStepKind::vendor_registry: return "vendor-registry";
    case ProbeStepKind::trial: return "trial";
    }
    return "unknown";
}

/// @brief Names how a probe step ended.
enum class ProbeResult {
    /// @brief The step read what it asked.
    ok,
    /// @brief The device or the driver does not offer what the step asked.
    unsupported,
    /// @brief The step failed.
    failed,
    /// @brief The step was not tried.
    skipped,
};

/// @brief Gets the code of a probe result in the passport document.
/// @param result The result.
/// @return The code, with static storage; `unknown` for a value this version does not name.
[[nodiscard]] constexpr std::string_view code_of(ProbeResult result) noexcept
{
    switch (result) {
    case ProbeResult::ok: return "ok";
    case ProbeResult::unsupported: return "unsupported";
    case ProbeResult::failed: return "failed";
    case ProbeResult::skipped: return "skipped";
    }
    return "unknown";
}

/// @brief Names a condition a probe noticed and went on from.
enum class PassportNotice {
    /// @brief The model is not in the registry of the makers.
    bda_unknown,
    /// @brief The registry has the model but no calibrated measure.
    bda_uncalibrated,
    /// @brief A device path held an invalid USB identifier.
    bda_malformed_id,
    /// @brief The driver lists a delivery system this library has no name for.
    unknown_delivery_system,
    /// @brief The frontend reports no scale for a statistic until it has locked.
    statistics_not_reported,
    /// @brief The table of device quirks removed a delivery system the driver lists but cannot tune.
    quirk_applied,
    /// @brief The driver reports a statistic in a scale this library has no name for.
    statistic_scale_unknown,
};

/// @brief Gets the code of a notice in the passport document.
/// @param notice The notice.
/// @return The code, with static storage; `unknown` for a value this version does not name.
[[nodiscard]] constexpr std::string_view code_of(PassportNotice notice) noexcept
{
    switch (notice) {
    case PassportNotice::bda_unknown: return "BDA_UNKNOWN";
    case PassportNotice::bda_uncalibrated: return "BDA_UNCALIBRATED";
    case PassportNotice::bda_malformed_id: return "BDA_MALFORMED_ID";
    case PassportNotice::unknown_delivery_system: return "UNKNOWN_DELIVERY_SYSTEM";
    case PassportNotice::statistics_not_reported: return "STATISTICS_NOT_REPORTED";
    case PassportNotice::quirk_applied: return "QUIRK_APPLIED";
    case PassportNotice::statistic_scale_unknown: return "STATISTIC_SCALE_UNKNOWN";
    }
    return "unknown";
}

/// @brief Holds an inclusive range of a quantity.
struct Range {
    /// @brief The lowest value.
    std::uint64_t min;
    /// @brief The highest value.
    std::uint64_t max;
};

/// @brief Holds the optional abilities of a reception system; an ability the probe did not read is nothing, never false.
struct PassportFeatures {
    /// @brief Whether the frontend selects among several pipes of a multiple-stream carrier.
    std::optional<bool> multiple_plp{};
    /// @brief Whether the frontend drives a satellite switch.
    std::optional<bool> diseqc{};
    /// @brief Whether the frontend detects the error correction itself.
    std::optional<bool> fec_auto{};
};

/// @brief Describes one delivery system a device receives.
struct PassportSystem {
    /// @brief The system.
    DeliverySystem system;
    /// @brief The carrier frequencies the frontend covers, in hertz.
    std::optional<Range> frequency_hz{};
    /// @brief The symbol rates the frontend covers, in symbols per second.
    std::optional<Range> symbol_rate{};
    /// @brief The channel widths the frontend is stated to receive, in hertz.
    std::vector<std::uint32_t> bandwidths_hz{};
    /// @brief The modulations the frontend is stated to receive.
    std::vector<Modulation> modulations{};
    /// @brief The optional abilities.
    PassportFeatures features{};
};

/// @brief Describes one measurement a device offers.
struct PassportMeasure {
    /// @brief What it reports.
    MeasureKind kind;
    /// @brief The unit it is read in.
    MeasureUnit unit;
    /// @brief How far the value can be trusted.
    MeasureScale scale;
    /// @brief Where it is read from.
    MeasureSource source;
};

/// @brief Records how one step of a probe ended.
struct PassportStep {
    /// @brief The step.
    ProbeStepKind step;
    /// @brief How it ended.
    ProbeResult result;
    /// @brief The failure that ended it, or nothing when it did not end badly.
    std::optional<Error> failure{};
};

/// @brief Records a trial tuning made while reading a passport.
struct PassportTrial {
    /// @brief The system tried.
    DeliverySystem system;
    /// @brief The carrier frequency tried, in hertz.
    std::uint64_t frequency_hz;
    /// @brief The failure that kept the tuner from locking, or nothing when it locked.
    std::optional<Error> failure{};
    /// @brief The milliseconds the lock took, when it locked.
    std::optional<std::uint32_t> lock_millis{};
};

/// @brief Describes what a probe read of one device, without anything that identifies a person or a machine.
/// @details A field the probe did not read is nothing, never false or zero. Every closed set of values is an
/// enumeration with its `code_of`, the code the passport document of `docs/native-api.md` carries; a value added in a
/// later version is an enumerator, which a `switch` without a default label reports at its compiler.
struct Passport {
    /// @brief The version of the document the values follow.
    std::uint32_t schema;
    /// @brief The system it was read on.
    PassportPlatform platform;
    /// @brief The position of the device in the list `Session::devices` returns.
    std::size_t ordinal;
    /// @brief The USB vendor identifier, when the driver exposes a valid one.
    std::optional<std::uint16_t> vendor_id{};
    /// @brief The USB product identifier, when the driver exposes a valid one.
    std::optional<std::uint16_t> product_id{};
    /// @brief The model, cut at any instance text and at most 64 characters long.
    std::string model;
    /// @brief The name of the driver, when it gives one.
    std::optional<std::string> driver_name{};
    /// @brief The version of the driver, when it gives one.
    std::optional<std::string> driver_version{};
    /// @brief The delivery systems read, in the order the device lists them.
    std::vector<PassportSystem> systems{};
    /// @brief The measurements the device offers.
    std::vector<PassportMeasure> measures{};
    /// @brief The number of the group of tuners the device topology puts this tuner in, as a fact; whether a group shares a
    /// demodulator is for the reader to conclude.
    std::optional<std::uint32_t> tuner_group{};
    /// @brief How each step of the probe ended.
    std::vector<PassportStep> steps{};
    /// @brief The notices the probe raised.
    std::vector<PassportNotice> notices{};
    /// @brief The trial tuning, when one was asked.
    std::optional<PassportTrial> trial{};
    /// @brief What the device is doing, as `Device::state` gives it when the passport is read.
    DeviceState state = DeviceState::ready;
    /// @brief How the device is connected to the machine, as `Device::connection` gives it.
    DeviceConnection connection = DeviceConnection::unknown;
};

} // namespace qvntuner
