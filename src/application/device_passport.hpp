#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "application/tuner.hpp"

namespace qvn::application {

/// @brief Holds a short text a driver gives, with everything that could identify a machine or a person cut away.
/// @details The text keeps ASCII letters, digits, spaces and `.-_+()`. A path separator, `#`, `{`, `}` or `:` ends the
/// text there, since a driver text can carry an instance path after the model; any other character is dropped. The text
/// is at most 64 characters, and a text left empty reads `unknown`. A run of six or more digits, which may be a serial number,
/// is taken out; shorter runs, such as a model number or a USB identifier, stay.
class DeviceText final {
public:
    /// @brief The most characters a text keeps.
    static constexpr std::size_t max_length = 64;

    /// @brief The shortest run of digits that is taken out of a text whole, since it may be a serial number.
    static constexpr std::size_t shortest_digit_run_removed = 6;

    /// @brief The most characters of a driver text that are read.
    static constexpr std::size_t max_scanned = 1024;

    /// @brief Makes a text from what a driver gives.
    /// @param text The text as the driver gives it.
    explicit DeviceText(std::string_view text);

    /// @brief Gets the filtered text.
    /// @return The text, valid while this object lives.
    [[nodiscard]] std::string_view view() const noexcept { return text_; }

    /// @brief Compares two texts.
    /// @return `true` if both hold the same characters; otherwise, `false`.
    [[nodiscard]] friend bool operator==(const DeviceText&, const DeviceText&) noexcept = default;

private:
    std::string text_;
};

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

/// @brief Gets the stable code of a platform.
/// @param platform The platform.
/// @return The code the passport document carries.
[[nodiscard]] constexpr std::string_view code_of(PassportPlatform platform) noexcept
{
    switch (platform) {
    case PassportPlatform::windows: return "windows";
    case PassportPlatform::linux_dvb: return "linux";
    case PassportPlatform::macos: return "macos";
    case PassportPlatform::network: return "network";
    }
    std::unreachable();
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

/// @brief Gets the stable code of a probe result.
/// @param result The result.
/// @return The code the passport document carries.
[[nodiscard]] constexpr std::string_view code_of(ProbeResult result) noexcept
{
    switch (result) {
    case ProbeResult::ok: return "ok";
    case ProbeResult::unsupported: return "unsupported";
    case ProbeResult::failed: return "failed";
    case ProbeResult::skipped: return "skipped";
    }
    std::unreachable();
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

/// @brief Gets the stable code of a measurement kind.
/// @param kind The kind.
/// @return The code the passport document carries.
[[nodiscard]] constexpr std::string_view code_of(MeasureKind kind) noexcept
{
    switch (kind) {
    case MeasureKind::strength: return "strength";
    case MeasureKind::quality: return "quality";
    case MeasureKind::snr: return "snr";
    case MeasureKind::ber: return "ber";
    }
    std::unreachable();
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

/// @brief Gets the stable code of a measurement unit.
/// @param unit The unit.
/// @return The code the passport document carries.
[[nodiscard]] constexpr std::string_view code_of(MeasureUnit unit) noexcept
{
    switch (unit) {
    case MeasureUnit::dbm: return "dBm";
    case MeasureUnit::db: return "dB";
    case MeasureUnit::percent: return "percent";
    case MeasureUnit::raw: return "raw";
    case MeasureUnit::count: return "count";
    }
    std::unreachable();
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

/// @brief Gets the stable code of a measurement scale.
/// @param scale The scale.
/// @return The code the passport document carries.
[[nodiscard]] constexpr std::string_view code_of(MeasureScale scale) noexcept
{
    switch (scale) {
    case MeasureScale::calibrated: return "calibrated";
    case MeasureScale::uncalibrated: return "uncalibrated";
    case MeasureScale::unknown: return "unknown";
    }
    std::unreachable();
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

/// @brief Gets the stable code of a measurement source.
/// @param source The source.
/// @return The code the passport document carries.
[[nodiscard]] constexpr std::string_view code_of(MeasureSource source) noexcept
{
    switch (source) {
    case MeasureSource::bda_vendor: return "bda-vendor";
    case MeasureSource::bda_standard: return "bda-standard";
    case MeasureSource::linux_dtv_stat: return "linux-dtv-stat";
    case MeasureSource::usb_socket: return "usb-socket";
    case MeasureSource::sat_ip: return "sat-ip";
    }
    std::unreachable();
}

/// @brief Names a delivery system as TSDuck, and so the tuner inventory, spells it.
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
/// @return The name the tuner inventory uses for it.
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
    std::unreachable();
}

/// @brief The unit a Linux frontend reports the frequencies of a delivery system in.
enum class FrequencyUnit {
    /// @brief Hertz, as terrestrial and cable systems are counted.
    hertz,
    /// @brief Kilohertz, as satellite systems are counted.
    kilohertz,
};

/// @brief What the library knows about how a delivery system is received.
struct DeliveryTraits {
    /// @brief The system the row describes.
    DeliverySystem system;
    /// @brief The unit its frequencies are reported in.
    FrequencyUnit frequency_unit;
    /// @brief Whether a carrier has a symbol rate.
    bool symbol_rate;
    /// @brief Whether a carrier holds pipes that a receiver selects among.
    bool pipes;
    /// @brief Whether the modulations are vestigial sideband ones.
    bool vestigial;
};

/// @brief One row for each delivery system, in the order of the enumeration. A new system is a row here, and nothing answers false for it.
inline constexpr std::array<DeliveryTraits, 19> delivery_traits{{
    {DeliverySystem::dvb_s, FrequencyUnit::kilohertz, true, false, false},
    {DeliverySystem::dvb_s2, FrequencyUnit::kilohertz, true, true, false},
    {DeliverySystem::dvb_s_turbo, FrequencyUnit::kilohertz, true, false, false},
    {DeliverySystem::dvb_t, FrequencyUnit::hertz, false, false, false},
    {DeliverySystem::dvb_t2, FrequencyUnit::hertz, false, true, false},
    {DeliverySystem::dvb_c, FrequencyUnit::hertz, true, false, false},
    {DeliverySystem::dvb_c_annex_b, FrequencyUnit::hertz, true, false, false},
    {DeliverySystem::dvb_c_annex_c, FrequencyUnit::hertz, true, false, false},
    {DeliverySystem::dvb_c2, FrequencyUnit::hertz, true, true, false},
    {DeliverySystem::dvb_h, FrequencyUnit::hertz, false, false, false},
    {DeliverySystem::isdb_s, FrequencyUnit::kilohertz, true, false, false},
    {DeliverySystem::isdb_t, FrequencyUnit::hertz, false, false, false},
    {DeliverySystem::isdb_c, FrequencyUnit::hertz, true, false, false},
    {DeliverySystem::atsc, FrequencyUnit::hertz, false, false, true},
    {DeliverySystem::atsc_mh, FrequencyUnit::hertz, false, false, true},
    {DeliverySystem::dtmb, FrequencyUnit::hertz, false, false, false},
    {DeliverySystem::cmmb, FrequencyUnit::hertz, false, false, false},
    {DeliverySystem::dab, FrequencyUnit::hertz, false, false, false},
    {DeliverySystem::dss, FrequencyUnit::kilohertz, true, false, false},
}};
static_assert(
    [] {
        for (std::size_t at = 0; at < delivery_traits.size(); ++at) {
            if (static_cast<std::size_t>(delivery_traits[at].system) != at) { return false; }
        }
        return delivery_traits.size() == static_cast<std::size_t>(DeliverySystem::dss) + 1;
    }(),
    "delivery_traits must have one row for each system, in the order of the enumeration");

/// @brief Gets how a delivery system is received.
/// @param system The system.
/// @return Its row of `delivery_traits`.
[[nodiscard]] constexpr const DeliveryTraits& traits_of(DeliverySystem system) noexcept
{
    return delivery_traits[static_cast<std::size_t>(system)];
}

/// @brief Every delivery system, in the order of the enumeration, as the rows of `delivery_traits` name them.
inline constexpr auto all_delivery_systems = [] {
    std::array<DeliverySystem, delivery_traits.size()> systems{};
    for (std::size_t at = 0; at < systems.size(); ++at) { systems[at] = delivery_traits[at].system; }
    return systems;
}();

/// @brief Finds the delivery system a code names.
/// @param code A code as `code_of` writes it.
/// @return The system, or nothing when no system has that code.
[[nodiscard]] inline std::optional<DeliverySystem> delivery_system_named(std::string_view code) noexcept
{
    const auto found = std::ranges::find_if(all_delivery_systems, [code](DeliverySystem each) { return code_of(each) == code; });
    if (found == all_delivery_systems.end()) { return std::nullopt; }
    return *found;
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
/// @return The name the passport document carries.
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
    std::unreachable();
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

/// @brief Gets the name of a probe step.
/// @param step The step.
/// @return The name the passport document carries.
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
    std::unreachable();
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

/// @brief Gets the code of a notice.
/// @param notice The notice.
/// @return The code the passport document carries.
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
    std::unreachable();
}

/// @brief Holds an inclusive range of a quantity.
struct ValueRange {
    /// @brief The lowest value.
    std::uint64_t min;
    /// @brief The highest value.
    std::uint64_t max;

    /// @brief Compares two ranges field by field.
    /// @return `true` if every field is equal; otherwise, `false`.
    [[nodiscard]] friend bool operator==(const ValueRange&, const ValueRange&) noexcept = default;
};

/// @brief Holds the optional abilities of a reception system; an ability not read is nothing, never false.
struct SystemFeatures {
    /// @brief Whether the frontend selects among several pipes of a multiple-stream carrier.
    std::optional<bool> multiple_plp;
    /// @brief Whether the frontend drives a satellite switch.
    std::optional<bool> diseqc;
    /// @brief Whether the frontend detects the error correction itself.
    std::optional<bool> fec_auto;

    /// @brief Compares two sets of abilities field by field.
    /// @return `true` if every field is equal; otherwise, `false`.
    [[nodiscard]] friend bool operator==(const SystemFeatures&, const SystemFeatures&) noexcept = default;
};

/// @brief Describes one delivery system a device receives.
struct ReceptionSystem {
    /// @brief The system.
    DeliverySystem system;
    /// @brief The carrier frequencies the frontend covers, in hertz.
    std::optional<ValueRange> frequency_hertz;
    /// @brief The symbol rates the frontend covers, in symbols per second.
    std::optional<ValueRange> symbol_rate;
    /// @brief The channel widths the frontend is stated to receive, in hertz.
    std::vector<std::uint32_t> bandwidths_hertz;
    /// @brief The modulations the frontend is stated to receive.
    std::vector<Modulation> modulations;
    /// @brief The optional abilities.
    SystemFeatures features;

    /// @brief Compares two reception systems field by field.
    /// @return `true` if every field is equal; otherwise, `false`.
    [[nodiscard]] friend bool operator==(const ReceptionSystem&, const ReceptionSystem&) = default;
};

/// @brief Describes one measurement a device offers.
struct Measure {
    /// @brief What it reports.
    MeasureKind kind;
    /// @brief The unit it is read in.
    MeasureUnit unit;
    /// @brief How far the value can be trusted.
    MeasureScale scale;
    /// @brief Where it is read from.
    MeasureSource source;

    /// @brief Compares two measures field by field.
    /// @return `true` if every field is equal; otherwise, `false`.
    [[nodiscard]] friend bool operator==(const Measure&, const Measure&) noexcept = default;
};

/// @brief Names the driver of a device; a field the driver does not give is nothing.
struct DriverIdentity {
    /// @brief The driver name.
    std::optional<DeviceText> name;
    /// @brief The driver version.
    std::optional<DeviceText> version;

    /// @brief Compares two driver identities field by field.
    /// @return `true` if every field is equal; otherwise, `false`.
    [[nodiscard]] friend bool operator==(const DriverIdentity&, const DriverIdentity&) = default;
};

/// @brief Identifies a device model, never one device of it.
struct DeviceIdentity {
    /// @brief The position of the device in the inventory.
    std::size_t ordinal;
    /// @brief The USB vendor, when the driver exposes a valid identifier.
    std::optional<std::uint16_t> vendor_id;
    /// @brief The USB product, when the driver exposes a valid identifier.
    std::optional<std::uint16_t> product_id;
    /// @brief The device text without any instance text.
    DeviceText model;
    /// @brief The driver.
    DriverIdentity driver;

    /// @brief Compares two device identities field by field.
    /// @return `true` if every field is equal; otherwise, `false`.
    [[nodiscard]] friend bool operator==(const DeviceIdentity&, const DeviceIdentity&) = default;
};

/// @brief Records how one step of a probe ended.
struct ProbeStep {
    /// @brief The step.
    ProbeStepKind step;
    /// @brief How it ended.
    ProbeResult result;
    /// @brief The failure that ended it, when it did not end well.
    std::optional<TunerError> code;

    /// @brief Compares two probe steps field by field.
    /// @return `true` if every field is equal; otherwise, `false`.
    [[nodiscard]] friend bool operator==(const ProbeStep&, const ProbeStep&) = default;
};

/// @brief Records a trial tuning made while reading a passport.
struct TrialResult {
    /// @brief The system tried.
    DeliverySystem system;
    /// @brief The carrier frequency tried, in hertz.
    std::uint64_t frequency_hertz;
    /// @brief Why the trial did not lock, or nothing when it did.
    std::optional<TunerError> failure;
    /// @brief The milliseconds the lock took, when it locked.
    std::optional<std::uint32_t> lock_millis;

    /// @brief Compares two trial results field by field.
    /// @return `true` if every field is equal; otherwise, `false`.
    [[nodiscard]] friend bool operator==(const TrialResult&, const TrialResult&) = default;
};

/// @brief Describes what a probe read of one device, without anything that identifies a person or a machine.
struct DevicePassport {
    /// @brief The version of the document this passport is written as.
    static constexpr std::uint32_t schema = 1;

    /// @brief The system it was read on.
    PassportPlatform platform;
    /// @brief The device.
    DeviceIdentity device;
    /// @brief The delivery systems read, in the order the device lists them.
    std::vector<ReceptionSystem> systems;
    /// @brief The measurements the device offers.
    std::vector<Measure> measures;
    /// @brief The number of the group of tuners the device topology puts this tuner in, as a fact; whether a group shares a
    /// demodulator is for the reader to conclude.
    std::optional<std::uint32_t> tuner_group;
    /// @brief How each step of the probe ended.
    std::vector<ProbeStep> steps;
    /// @brief The notices the vendor registry and the probe raised.
    std::vector<PassportNotice> notices;
    /// @brief The trial tuning, when one was asked.
    std::optional<TrialResult> trial;

    /// @brief Compares two passports field by field.
    /// @return `true` if every field is equal; otherwise, `false`.
    [[nodiscard]] friend bool operator==(const DevicePassport&, const DevicePassport&) = default;
};

} // namespace qvn::application
