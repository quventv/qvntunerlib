#pragma once

/// @file
/// @brief Defines the values the library hands to its callers.

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace qvntuner {

/// @brief Describes one channel of the line-up.
struct Channel {
    /// @brief The number the line-up gives the channel; unique within the line-up.
    std::uint32_t number;
    /// @brief The name the broadcaster gives the service, in UTF-8.
    std::string name;
    /// @brief The identifier of the original network the service belongs to.
    std::uint16_t original_network;
    /// @brief The identifier of the transport stream that carries the service.
    std::uint16_t transport_stream;
    /// @brief The identifier of the service within its transport stream.
    std::uint16_t service;
    /// @brief The frequency of the carrier, in hertz.
    std::uint64_t frequency_hz;
};

/// @brief Tells how the line-up came to be.
enum class LineupOrigin {
    /// @brief The line-up holds nothing: no scan has completed and none was stored.
    empty,
    /// @brief The line-up was read from the data folder when the session opened.
    restored,
    /// @brief The line-up is the result of a scan that completed in this session.
    scanned,
};

/// @brief Tells how the last scan that ended did so.
enum class ScanOutcome {
    /// @brief No scan has ended since the session opened.
    none,
    /// @brief The line-up was replaced with what the scan found.
    completed,
    /// @brief The scan was stopped, or the tuner was taken or left; the line-up was kept.
    interrupted,
    /// @brief The scan found no service; the line-up was kept.
    nothing_found,
};

/// @brief Describes one carrier group of a scan.
struct ScanBand {
    /// @brief The frequency the group asks, in hertz.
    std::uint64_t frequency_hz;
    /// @brief The number of services read from the group, or nothing while the group has not been asked.
    std::optional<std::size_t> services;
};

/// @brief Describes where a scan stands.
struct ScanStatus {
    /// @brief Whether a scan is running.
    bool running = false;
    /// @brief The carrier groups consumed so far by the running scan or the last one.
    std::size_t asked = 0;
    /// @brief The carrier groups the scan has to ask, those discovered on the way included.
    std::size_t total = 0;
    /// @brief The services found so far.
    std::size_t services = 0;
    /// @brief How the last scan that ended did so.
    ScanOutcome outcome = ScanOutcome::none;
    /// @brief The number of groups consumed before this attempt, when it resumes an interrupted scan.
    std::optional<std::size_t> resumed_from{};
    /// @brief The carrier groups in the order they are asked; while a scan runs, the first one not yet asked is current.
    std::vector<ScanBand> band{};
    /// @brief The first service names read, without repeats, in the order they were read.
    std::vector<std::string> preview{};
    /// @brief The latest generation reserved for a scan; it only grows and survives a restart when a data folder is set.
    std::uint64_t generation = 0;
};

/// @brief Holds one reading of a signal with its unit.
struct SignalMeasure {
    /// @brief Names the unit of a measure.
    enum class Unit {
        /// @brief A count of events.
        counter,
        /// @brief A percentage from 0 to 100.
        percent,
        /// @brief Thousandths of a decibel.
        millidecibel,
    };

    /// @brief The value, in the unit.
    std::int64_t value;
    /// @brief The unit of the value.
    Unit unit;
};

/// @brief Holds what one open tuner measures.
struct SignalReading {
    /// @brief The zero-based index of the tuner.
    std::size_t tuner;
    /// @brief Whether the tuner holds its lock.
    bool locked;
    /// @brief The strength of the signal, or nothing when the device does not report it.
    std::optional<SignalMeasure> strength{};
    /// @brief The ratio of the signal to the noise, or nothing when the device does not report it.
    std::optional<SignalMeasure> noise_ratio{};
    /// @brief The quality of the signal as a percentage, or nothing when the device does not report it.
    std::optional<SignalMeasure> quality{};
};

/// @brief Describes one tuner of the machine.
struct Device {
    /// @brief The name the system gives the device.
    std::string name;
    /// @brief The detail that tells two devices of one name apart.
    std::string detail;
    /// @brief The reception systems the device offers, such as `DVB-T` or `DVB-T2`.
    std::vector<std::string> systems;
    /// @brief The USB vendor identifier, or nothing when the device is not a USB one or does not say.
    std::optional<std::uint16_t> vendor_id{};
    /// @brief The USB product identifier, or nothing when the device is not a USB one or does not say.
    std::optional<std::uint16_t> product_id{};
};

/// @brief Tells why a channel stream gave no bytes.
enum class StreamEnd {
    /// @brief The source ended and the channel is lost; the stream gives nothing more.
    source_ended,
    /// @brief The reader fell behind by more than the buffer of the stream and was cut off.
    too_slow,
    /// @brief Nothing arrived within the wait; the stream is still open and can be read again.
    idle,
};

/// @brief Describes a tuner held for a recording.
struct RecordingLease {
    /// @brief The opaque identifier of the lease, valid within the session that made it.
    std::string id;
    /// @brief The number of the channel the lease holds.
    std::uint32_t channel;
    /// @brief The zero-based index of the tuner the lease holds.
    std::size_t tuner;
};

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
    /// @brief The name of the system as `Device::systems` spells it, such as `DVB-T2`.
    std::string name;
    /// @brief The carrier frequencies the frontend covers, in hertz.
    std::optional<Range> frequency_hz{};
    /// @brief The symbol rates the frontend covers, in symbols per second.
    std::optional<Range> symbol_rate{};
    /// @brief The channel widths the frontend is stated to receive, in hertz.
    std::vector<std::uint32_t> bandwidths_hz{};
    /// @brief The modulations the frontend is stated to receive, such as `QPSK` or `64-QAM`.
    std::vector<std::string> modulations{};
    /// @brief The optional abilities.
    PassportFeatures features{};
};

/// @brief Describes one measurement a device offers.
struct PassportMeasure {
    /// @brief What it reports: `strength`, `quality`, `snr` or `ber`.
    std::string kind;
    /// @brief The unit it is read in: `dBm`, `dB`, `percent`, `raw` or `count`.
    std::string unit;
    /// @brief How far the value can be trusted: `calibrated`, `uncalibrated` or `unknown`.
    std::string scale;
    /// @brief Where it is read from: `bda-vendor`, `bda-standard`, `linux-dtv-stat`, `usb-socket` or `sat-ip`.
    std::string source;
};

/// @brief Records how one step of a probe ended.
struct PassportStep {
    /// @brief The step: `open`, `info`, `delivery-systems`, `statistics`, `topology`, `vendor-registry` or `trial`.
    std::string step;
    /// @brief How it ended: `ok`, `unsupported`, `failed` or `skipped`.
    std::string result;
    /// @brief The code of the failure that ended it, such as `tuner.busy`, or nothing when it did not end badly.
    std::optional<std::string> code{};
};

/// @brief Records a trial tuning made while reading a passport.
struct PassportTrial {
    /// @brief The name of the system tried.
    std::string system;
    /// @brief The carrier frequency tried, in hertz.
    std::uint64_t frequency_hz;
    /// @brief The code of the failure that kept the tuner from locking, or nothing when it locked.
    std::optional<std::string> failure{};
    /// @brief The milliseconds the lock took, when it locked.
    std::optional<std::uint32_t> lock_millis{};
};

/// @brief Describes what a probe read of one device, without anything that identifies a person or a machine.
/// @details A field the probe did not read is nothing, never false or zero. The strings are the codes of the passport
/// document of `docs/native-api.md`, which a later version of the library may extend with values.
struct Passport {
    /// @brief The version of the document the values follow.
    std::uint32_t schema;
    /// @brief The system it was read on: `windows`, `linux`, `macos` or `network`.
    std::string platform;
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
    /// @brief The group of tuners that share one demodulator, only when the topology of the device says so.
    std::optional<std::uint32_t> shared_demodulator_group{};
    /// @brief How each step of the probe ended.
    std::vector<PassportStep> steps{};
    /// @brief The notices the probe raised, such as `BDA_UNKNOWN`.
    std::vector<std::string> notices{};
    /// @brief The trial tuning, when one was asked.
    std::optional<PassportTrial> trial{};
};

} // namespace qvntuner