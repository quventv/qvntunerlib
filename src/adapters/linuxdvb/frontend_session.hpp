#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "application/tuner.hpp"

namespace qvn::adapters::linuxdvb {

/// @brief Names why a frontend could not be read.
enum class FrontendFault {
    /// @brief The frontend or the driver does not offer what was asked.
    unsupported,
    /// @brief Another program holds the frontend.
    busy,
    /// @brief The frontend is not there, or left.
    gone,
    /// @brief The read failed in a way this build does not name.
    failed,
};

/// @brief Gets the tuner failure a fault stands for.
/// @param fault The fault.
/// @return The failure, or nothing for `FrontendFault::unsupported`, which is not a failure of the tuner.
[[nodiscard]] constexpr std::optional<application::TunerError> tuner_error_of(FrontendFault fault) noexcept
{
    switch (fault) {
    case FrontendFault::unsupported: return std::nullopt;
    case FrontendFault::busy: return application::TunerError::busy;
    case FrontendFault::gone: return application::TunerError::gone;
    case FrontendFault::failed: return application::TunerError::failed;
    }
    return application::TunerError::failed;
}

/// @brief Holds the description a frontend gives of itself.
struct FrontendInfo {
    /// @brief The frontend name the driver reports.
    std::string name;
    /// @brief The lowest frequency, in hertz for terrestrial and cable systems and in kilohertz for satellite ones.
    std::uint32_t frequency_min;
    /// @brief The highest frequency, in the unit of `frequency_min`.
    std::uint32_t frequency_max;
    /// @brief The lowest symbol rate, in symbols per second.
    std::uint32_t symbol_rate_min;
    /// @brief The highest symbol rate, in symbols per second.
    std::uint32_t symbol_rate_max;
    /// @brief The capability bits, the `FE_CAN_*` flags of the kernel header.
    std::uint32_t caps;
};

/// @brief Names the scale a frontend reports a statistic in.
enum class StatisticScale : std::uint8_t {
    /// @brief The frontend does not report the statistic.
    not_available = 0,
    /// @brief Thousandths of a decibel.
    decibel = 1,
    /// @brief A relative value from 0 to 65535.
    relative = 2,
    /// @brief A count of events.
    counter = 3,
    /// @brief The kernel reported a scale this build does not know; the statistic is not read and the passport says so.
    unrecognised = 4,
};

/// @brief Holds the scale each statistic the probe reads is offered in.
struct StatisticsOffer {
    /// @brief The signal strength.
    StatisticScale signal_strength;
    /// @brief The carrier to noise ratio.
    StatisticScale carrier_noise;
    /// @brief The bit errors before error correction.
    StatisticScale error_bits;
};

/// @brief Reads one frontend without tuning it or writing a property.
class FrontendSession {
public:
    virtual ~FrontendSession() = default;

    /// @brief Reads the description of the frontend.
    /// @return The description, or why it could not be read.
    [[nodiscard]] virtual std::expected<FrontendInfo, FrontendFault> info() = 0;

    /// @brief Reads the delivery systems of the frontend.
    /// @return The numbers of the Linux DVB interface in the order the driver lists them, or why they could not be read.
    [[nodiscard]] virtual std::expected<std::vector<std::uint32_t>, FrontendFault> delivery_systems() = 0;

    /// @brief Reads the scale of each statistic the frontend offers.
    /// @return The offer, or why it could not be read.
    [[nodiscard]] virtual std::expected<StatisticsOffer, FrontendFault> statistics() = 0;

protected:
    FrontendSession() = default;
    FrontendSession(const FrontendSession&) = default;
    FrontendSession& operator=(const FrontendSession&) = default;
};

/// @brief Opens a frontend for reading.
class FrontendOpener {
public:
    virtual ~FrontendOpener() = default;

    /// @brief Opens a frontend without taking it from another program.
    /// @param adapter The adapter number.
    /// @param frontend The frontend number on the adapter.
    /// @return The session, or why the frontend could not be opened.
    [[nodiscard]] virtual std::expected<std::unique_ptr<FrontendSession>, FrontendFault> open(std::size_t adapter, std::size_t frontend) const = 0;

protected:
    FrontendOpener() = default;
    FrontendOpener(const FrontendOpener&) = default;
    FrontendOpener& operator=(const FrontendOpener&) = default;
};

} // namespace qvn::adapters::linuxdvb
