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

/// @brief Says what the simulation makes of the group a passport numbers a tuner in.
enum class TunerGroups {
    /// @brief Tuners of one group hold the same carrier or none, as tuners on one demodulator do.
    exclusive,
    /// @brief The group is only a number; every tuner holds its own carrier.
    independent,
};

/// @brief Chooses what the simulation does where the passport states only a fact.
struct SimulatedRules {
    /// @brief What a group means. The passport states it as a fact and draws no conclusion; the bench chooses one here.
    TunerGroups groups = TunerGroups::exclusive;
};

/// @brief Holds the devices and the carriers of a simulated reception, and decides what each device can tune.
/// @details A device tunes a carrier only if its passport lists the delivery system, the frequency, the bandwidth or symbol rate and,
/// for a stream with a DVB-T2 PLP, the multiple-PLP feature; a PLP of satellite or cable multistream is not modelled. Where the rules
/// make groups exclusive, tuners of one group cannot hold different carriers at once. What holds a device is a holder, the object that
/// tuned it, and only that object gives it up. Safe to call from several threads.
class SimulatedAir final {
public:
    /// @brief Makes the air.
    /// @param devices The passports of the devices, in the order of the tuner indices.
    /// @param carriers The carriers that exist.
    /// @param rules What the simulation concludes from the passports.
    /// @exception std::invalid_argument Two carriers share a frequency.
    SimulatedAir(std::vector<application::DevicePassport> devices, std::vector<SimulatedCarrier> carriers, SimulatedRules rules = {});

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
    /// @param holder The object that asks; it holds the device until it gives it up or another object tunes it.
    /// @param multiplex The multiplex.
    /// @return The carrier now held, or `gone` for an index past the last device, `failed` for what the passport does not list,
    /// `plp_unsupported` for a PLP the device cannot select, `busy` when a device sharing the demodulator holds another carrier,
    /// or `no_signal` when no carrier is on that frequency. A refusal leaves the device untuned.
    [[nodiscard]] std::expected<const SimulatedCarrier*, application::TunerError> tune(std::size_t index, const void* holder,
        const domain::Multiplex& multiplex);

    /// @brief Lets go of what a holder holds on a device; a device held by another object is left as it is.
    /// @param index The tuner index.
    /// @param holder The object that gives up.
    void release(std::size_t index, const void* holder) noexcept;

private:
    std::vector<application::DevicePassport> devices_;
    std::vector<SimulatedCarrier> carriers_;
    struct Hold {
        std::uint64_t frequency_hertz;
        const void* holder;
    };

    SimulatedRules rules_;
    std::mutex mutex_;
    std::map<std::size_t, Hold> held_;
};

} // namespace qvn::adapters