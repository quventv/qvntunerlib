#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace qvn::application {

/// @brief Holds a short text a driver gives, with everything that could identify a machine or a person cut away.
/// @details The text keeps ASCII letters, digits, spaces and `.-_+()`. A path separator, `#`, `{`, `}` or `:` ends the
/// text there, since a driver text can carry an instance path after the model; any other character is dropped. The text
/// is at most 64 characters, and a text left empty reads `unknown`.
class DeviceText final {
public:
    /// @brief The most characters a text keeps.
    static constexpr std::size_t max_length = 64;

    /// @brief Makes a text from what a driver gives.
    /// @param text The text as the driver gives it.
    explicit DeviceText(std::string_view text);

    /// @brief Gets the filtered text.
    /// @return The text, valid while this object lives.
    [[nodiscard]] std::string_view view() const noexcept { return name_; }

    /// @brief Compares two texts.
    [[nodiscard]] friend bool operator==(const DeviceText&, const DeviceText&) noexcept = default;

private:
    std::string name_;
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
    return "unknown";
}

/// @brief Holds an inclusive range of a quantity.
struct ValueRange {
    /// @brief The lowest value.
    std::uint64_t min;
    /// @brief The highest value.
    std::uint64_t max;

    /// @brief Compares two ranges.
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

    /// @brief Compares two sets of abilities.
    [[nodiscard]] friend bool operator==(const SystemFeatures&, const SystemFeatures&) noexcept = default;
};

/// @brief Describes one delivery system a device receives.
struct ReceptionSystem {
    /// @brief The system, named as `TunerDevice::systems` names it.
    std::string name;
    /// @brief The carrier frequencies the frontend covers, in hertz.
    std::optional<ValueRange> frequency_hertz;
    /// @brief The symbol rates the frontend covers, in symbols per second.
    std::optional<ValueRange> symbol_rate;
    /// @brief The channel widths the frontend is stated to receive, in hertz.
    std::vector<std::uint32_t> bandwidths_hertz;
    /// @brief The modulations the frontend is stated to receive.
    std::vector<std::string> modulations;
    /// @brief The optional abilities.
    SystemFeatures features;

    /// @brief Compares two systems.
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

    /// @brief Compares two measurements.
    [[nodiscard]] friend bool operator==(const Measure&, const Measure&) noexcept = default;
};

/// @brief Names the driver of a device; a field the driver does not give is nothing.
struct DriverIdentity {
    /// @brief The driver name.
    std::optional<DeviceText> name;
    /// @brief The driver version.
    std::optional<DeviceText> version;

    /// @brief Compares two identities.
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

    /// @brief Compares two identities.
    [[nodiscard]] friend bool operator==(const DeviceIdentity&, const DeviceIdentity&) = default;
};

/// @brief Records how one step of a probe ended.
struct ProbeStep {
    /// @brief The step, a constant name.
    std::string step;
    /// @brief How it ended.
    ProbeResult result;
    /// @brief The stable code of the failure that ended it, when it did not end well.
    std::optional<std::string> code;

    /// @brief Compares two steps.
    [[nodiscard]] friend bool operator==(const ProbeStep&, const ProbeStep&) = default;
};

/// @brief Records a trial tuning made while reading a passport.
struct TrialResult {
    /// @brief The system tried.
    std::string system;
    /// @brief The carrier tried, as the carrier grammar writes it.
    std::string carrier;
    /// @brief How the trial ended, as a tuner code or `locked`.
    std::string result;
    /// @brief The milliseconds the lock took, when it locked.
    std::optional<std::uint32_t> lock_millis;

    /// @brief Compares two trials.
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
    /// @brief The group of tuners sharing one demodulator, only when the device topology says so.
    std::optional<std::uint32_t> shared_demodulator_group;
    /// @brief How each step of the probe ended.
    std::vector<ProbeStep> steps;
    /// @brief The notices the vendor registry and the probe raised, as stable codes.
    std::vector<std::string> notices;
    /// @brief The trial tuning, when one was asked.
    std::optional<TrialResult> trial;

    /// @brief Compares two passports.
    [[nodiscard]] friend bool operator==(const DevicePassport&, const DevicePassport&) = default;
};

} // namespace qvn::application
