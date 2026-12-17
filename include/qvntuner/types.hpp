#pragma once

/// @file
/// @brief Defines the values the library hands to its callers.

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "qvntuner/devices.hpp"
#include "qvntuner/logo.hpp"
#include "qvntuner/service.hpp"

namespace qvntuner {

/// @brief Describes one channel of the line-up.
/// @details A channel whose carrier is not known has `frequency_hz` zero.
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
    /// @brief What the tables say of the service: its kind, its provider, its scrambling, its picture size and its streams.
    ServiceDetails details{};
    /// @brief What the archive of logos holds for the identity of the service, or nothing.
    std::optional<LogoInfo> logo{};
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

/// @brief Tells what the running scan or the last one was asked to visit.
enum class ScanOrigin {
    /// @brief No scan has been started since the session opened.
    none,
    /// @brief The plan the session is configured with.
    configured_plan,
    /// @brief A plan of the plan table named in the request.
    named_plan,
    /// @brief Carriers the caller chose.
    chosen_carriers,
};

/// @brief Gets the code of a scan origin in the documents of the HTTP interface.
/// @param origin The origin.
/// @return The code, with static storage; `unknown` for a value this version does not name.
[[nodiscard]] constexpr std::string_view code_of(ScanOrigin origin) noexcept
{
    switch (origin) {
    case ScanOrigin::none: return "none";
    case ScanOrigin::configured_plan: return "configured";
    case ScanOrigin::named_plan: return "plan";
    case ScanOrigin::chosen_carriers: return "carriers";
    }
    return "unknown";
}

/// @brief Describes one carrier group of a scan.
struct ScanBand {
    /// @brief The frequency the group asks, in hertz.
    std::uint64_t frequency_hz;
    /// @brief The number of services read from the group, or nothing while the group has not been asked.
    std::optional<std::size_t> services;
};

/// @brief Describes where a scan stands.
/// @details It leaves out the carriers that gave no services and the reason, which the HTTP interface reports as issues.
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
    /// @brief What the running scan or the last one was asked to visit.
    ScanOrigin origin = ScanOrigin::none;
    /// @brief The name of the plan a request named for the running scan or the last one; empty for the configured plan, for carriers and when none ran.
    std::string plan{};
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
    /// @brief Whether the tuner is held by a signal probe, so that the reading is the one a person pointing an antenna follows.
    bool probe = false;
};

/// @brief Describes one tuner of the machine.
/// @details The position of a device in the list `Session::devices` returns is stable for the life of the session: a device the
/// system stops listing stays at its position with `DeviceState::removed`, and takes the position again when it is connected
/// again. Two devices are the same when the identity the backend gives them is, which no interface shows; a backend that gives none
/// is told by name, detail and identifiers, so two units of one model that report the same detail are told apart only by the order
/// they appeared in. The list holds 64 devices at most; past that, a new device takes the position of the removed one that has been
/// gone longest.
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
    /// @brief What the device is doing; `DeviceState::removed` for a device the system no longer lists.
    DeviceState state = DeviceState::ready;
    /// @brief How the device is connected to the machine.
    DeviceConnection connection = DeviceConnection::unknown;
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

} // namespace qvntuner
