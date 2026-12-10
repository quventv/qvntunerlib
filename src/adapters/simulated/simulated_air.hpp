#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <map>
#include <mutex>
#include <vector>

#include "application/channel_numbering.hpp"
#include "application/device_passport.hpp"
#include "application/tuner.hpp"
#include "domain/multiplex.hpp"

namespace qvn::adapters {

/// @brief Describes a carrier that exists on the simulated air.
struct SimulatedCarrier {
    /// @brief The centre frequency, in hertz.
    std::uint64_t frequency_hertz;
    /// @brief The services a scan reads from it.
    std::vector<application::ScannedService> services;
    /// @brief The transport stream bytes a reception of it publishes once, when it starts.
    std::vector<std::uint8_t> packets;
};

/// @brief Holds the devices and the carriers of a simulated reception, and decides what each device can tune.
/// @details A device tunes a carrier only if its passport lists the delivery system, the frequency, the bandwidth or symbol rate and,
/// for a stream with a PLP, the multiple-PLP feature. Devices that share a demodulator in their passports cannot hold different
/// carriers at once. Safe to call from several threads.
class SimulatedAir final {
public:
    /// @brief Makes the air.
    /// @param devices The passports of the devices, in the order of the tuner indices.
    /// @param carriers The carriers that exist.
    /// @exception std::invalid_argument Two carriers share a frequency.
    SimulatedAir(std::vector<application::DevicePassport> devices, std::vector<SimulatedCarrier> carriers);

    /// @brief Gets how many devices there are.
    /// @return The count.
    [[nodiscard]] std::size_t tuners() const noexcept { return devices_.size(); }

    /// @brief Gets the passport of a device.
    /// @param index The tuner index.
    /// @return The passport.
    /// @exception std::out_of_range The index is past the last device.
    [[nodiscard]] const application::DevicePassport& passport(std::size_t index) const;

    /// @brief Tunes a device to a multiplex.
    /// @param index The tuner index.
    /// @param multiplex The multiplex.
    /// @return The carrier now held, or `gone` for an index past the last device, `failed` for what the passport does not list,
    /// `plp_unsupported` for a PLP the device cannot select, `busy` when a device sharing the demodulator holds another carrier,
    /// or `no_signal` when no carrier is on that frequency. A refusal leaves the device untuned.
    [[nodiscard]] std::expected<const SimulatedCarrier*, application::TunerError> tune(std::size_t index, const domain::Multiplex& multiplex);

    /// @brief Lets go of what a device holds.
    /// @param index The tuner index.
    void release(std::size_t index) noexcept;

private:
    std::vector<application::DevicePassport> devices_;
    std::vector<SimulatedCarrier> carriers_;
    std::mutex mutex_;
    std::map<std::size_t, std::uint64_t> held_;
};

} // namespace qvn::adapters