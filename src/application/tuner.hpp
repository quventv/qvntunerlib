#pragma once

#include <array>
#include <chrono>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <string_view>
#include <vector>

#include "application/channel_numbering.hpp"
#include "application/multiplex_sharing.hpp"
#include "application/scan_signal_observer.hpp"

namespace qvn::application {

/// @brief The inclusive maximum tuner lock wait in milliseconds.
inline constexpr std::uint32_t maximum_lock_wait_ms = 60'000;

/// @brief The lock wait a host uses when it is not told one; a wait of zero is refused by every tuner.
inline constexpr std::chrono::milliseconds default_lock_wait{8'000};

/// @brief Names why a tuner did not do what it was asked.
enum class TunerError {
    /// @brief Another holder has the tuner, or it was released a moment ago.
    busy,
    /// @brief The carrier gave no lock within the wait.
    no_signal,
    /// @brief The device left the machine.
    gone,
    /// @brief The tuner failed in a way this build does not name.
    failed,
    /// @brief Multiple DVB-T2 pipes were announced, but none was selected.
    plp_required,
    /// @brief The platform cannot select the requested DVB-T2 pipe.
    plp_unsupported,
    /// @brief Packets of the carrier arrived and no service table did within the wait of its scan.
    no_service_table,
    /// @brief The operation was cancelled by its caller.
    cancelled,
};

/// @brief Gets the stable code of a tuner failure.
/// @param error The failure.
/// @return A lowercase, dot-separated code.
[[nodiscard]] constexpr std::string_view code_of(TunerError error) noexcept
{
    switch (error) {
    case TunerError::busy:
        return "tuner.busy";
    case TunerError::no_signal:
        return "tuner.no_signal";
    case TunerError::gone:
        return "tuner.gone";
    case TunerError::failed:
        return "tuner.failed";
    case TunerError::plp_required:
        return "tuner.plp_required";
    case TunerError::plp_unsupported:
        return "tuner.plp_unsupported";
    case TunerError::no_service_table:
        return "tuner.no_service_table";
    case TunerError::cancelled:
        return "tuner.cancelled";
    }
    return "tuner.unknown";
}

/// @brief Reads a tuner failure from its stable code.
/// @param code The code, as `code_of` writes it.
/// @return The failure, or nothing for a code no failure carries.
[[nodiscard]] constexpr std::optional<TunerError> tuner_error_of(std::string_view code) noexcept
{
    constexpr std::array all{TunerError::busy, TunerError::no_signal, TunerError::gone, TunerError::failed,
        TunerError::plp_required, TunerError::plp_unsupported, TunerError::no_service_table,
        TunerError::cancelled};
    static_assert(all.size() == static_cast<std::size_t>(TunerError::cancelled) + 1, "A failure was added: list it here, and keep `cancelled` last.");
    for (const TunerError each : all) {
        if (code_of(each) == code) { return each; }
    }
    return std::nullopt;
}

/// @brief Determines whether a failure is a fault of the software.
/// @param error The failure.
/// @return `true` for a failure this build does not name; `false` for a condition of the antenna or the device.
[[nodiscard]] constexpr bool is_fault(TunerError error) noexcept
{
    return error == TunerError::failed;
}

/// @brief Defines what a scan asks of one tuner.
class Tuner {
public:
    virtual ~Tuner() = default;

    /// @brief Locks the tuner to a multiplex.
    /// @param multiplex The multiplex to lock to.
    /// @param observer The optional live scan observer; null for unobserved tuning.
    /// @return Nothing once locked, or why the tuner did not lock.
    [[nodiscard]] virtual std::expected<void, TunerError> tune(const domain::Multiplex& multiplex, ScanSignalObserver* observer) = 0;

    /// @brief Reads the services of the multiplex the tuner is locked to.
    /// @return The services its tables name, or why they could not be read.
    [[nodiscard]] virtual std::expected<std::vector<ScannedService>, TunerError> read_services() = 0;

protected:
    Tuner() = default;
    Tuner(const Tuner&) = default;
    Tuner& operator=(const Tuner&) = default;
};

/// @brief Describes carriers found by a tuner that can read delivery descriptors.
class CarrierDiscovery {
public:
    virtual ~CarrierDiscovery() = default;

    /// @brief Gets the carrier actually reported by the last successful tune, or nothing.
    /// @return The carrier, or null.
    [[nodiscard]] virtual std::shared_ptr<const domain::Multiplex> actual_carrier() const = 0;

    /// @brief Gets the additional carriers described by the most recent scan read.
    /// @return The carriers.
    [[nodiscard]] virtual std::vector<std::shared_ptr<const domain::Multiplex>> discovered_carriers() const = 0;

protected:
    CarrierDiscovery() = default;
};

} // namespace qvn::application
