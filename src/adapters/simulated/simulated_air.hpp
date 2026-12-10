#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <map>
#include <memory>
#include <mutex>
#include <vector>

#include "application/channel_numbering.hpp"
#include "application/device_passport.hpp"
#include "application/tuner.hpp"
#include "domain/contract.hpp"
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

/// @brief Says why a simulation could not be made.
enum class SimulationFault {
    /// @brief Two carriers share a frequency.
    duplicate_carrier,
};

/// @brief Names who holds a tuner of the simulated air; only the air issues one.
class HolderId final {
public:
    [[nodiscard]] friend bool operator==(const HolderId&, const HolderId&) noexcept = default;

private:
    friend class SimulatedAir;

    explicit HolderId(std::uint64_t value) noexcept : value_(value) {}

    std::uint64_t value_;
};

/// @brief Holds the devices and the carriers of a simulated reception, and decides what each device can tune.
/// @details A device tunes a carrier only if its passport lists the delivery system, the frequency, the bandwidth or symbol rate and,
/// for a stream with a DVB-T2 PLP, the multiple-PLP feature; a PLP of satellite or cable multistream is not modelled. Where the rules
/// make groups exclusive, tuners of one group cannot hold different carriers at once. What holds a device is a holder, and only that
/// holder gives it up; another holder that tunes the device takes it over. Safe to call from several threads.
class SimulatedAir final {
public:
    /// @brief Makes the air.
    /// @param devices The passports of the devices, in the order of the tuner indices.
    /// @param carriers The carriers that exist.
    /// @param rules What the simulation concludes from the passports.
    /// @return The air, or `duplicate_carrier` when two carriers share a frequency.
    [[nodiscard]] static std::expected<std::shared_ptr<SimulatedAir>, SimulationFault> make(std::vector<application::DevicePassport> devices,
        std::vector<SimulatedCarrier> carriers, SimulatedRules rules = {});

    /// @brief Gets how many devices there are.
    /// @return The count.
    [[nodiscard]] std::size_t tuners() const noexcept { return devices_.size(); }

    /// @brief Gets the passport of a device.
    /// @param index The tuner index; a precondition, it must be below `tuners()`.
    /// @return The passport.
    [[nodiscard]] const application::DevicePassport& passport(std::size_t index) const
    {
        QVN_EXPECTS(index < devices_.size());
        return devices_[index];
    }

    /// @brief Makes a holder that no other holder equals.
    /// @return The holder.
    [[nodiscard]] HolderId issue_holder() noexcept;

    /// @brief Tunes a device to a multiplex.
    /// @param index The tuner index.
    /// @param holder Who asks; it holds the device until it gives it up or another holder tunes it.
    /// @param multiplex The multiplex.
    /// @return The carrier now held, or `gone` for an index past the last device, `failed` for what the passport does not list,
    /// `plp_unsupported` for a PLP the device cannot select, `busy` when a device of the same group holds another carrier,
    /// or `no_signal` when no carrier is on that frequency. A refusal leaves the asking holder without the device.
    [[nodiscard]] std::expected<const SimulatedCarrier*, application::TunerError> tune(std::size_t index, HolderId holder,
        const domain::Multiplex& multiplex);

    /// @brief Lets go of what a holder holds on a device; a device held by another holder is left as it is.
    /// @param index The tuner index.
    /// @param holder Who gives up.
    void release(std::size_t index, HolderId holder) noexcept;

private:
    struct Hold {
        std::uint64_t frequency_hertz;
        HolderId holder;
    };

    SimulatedAir(std::vector<application::DevicePassport> devices, std::vector<SimulatedCarrier> carriers, SimulatedRules rules);

    void release_locked(std::size_t index, HolderId holder) noexcept;
    [[nodiscard]] std::expected<void, application::TunerError> check_group(std::size_t index, std::uint64_t frequency) const;
    [[nodiscard]] std::expected<const SimulatedCarrier*, application::TunerError> carrier_at(std::uint64_t frequency) const;

    std::vector<application::DevicePassport> devices_;
    std::vector<SimulatedCarrier> carriers_;
    SimulatedRules rules_;
    std::mutex mutex_;
    std::map<std::size_t, Hold> held_;
    std::uint64_t next_holder_ = 1;
};

/// @brief Holds one device of the air for one object, a tuner or a stream, and gives it up when the object ends.
class SimulatedHold final {
public:
    /// @brief Makes the hold of an object on a device; the device is not taken until `tune`.
    /// @param air The air, which is kept alive by the hold; a precondition, it is not null.
    /// @param index The tuner index.
    SimulatedHold(std::shared_ptr<SimulatedAir> air, std::size_t index) : air_(present(std::move(air))), index_(index), id_(air_->issue_holder()) {}

    SimulatedHold(const SimulatedHold&) = delete;
    SimulatedHold& operator=(const SimulatedHold&) = delete;

    /// @brief Gives up what the hold holds.
    ~SimulatedHold() { release(); }

    /// @brief Tunes the device as the holder of this hold.
    /// @param multiplex The multiplex.
    /// @return What `SimulatedAir::tune` answers.
    [[nodiscard]] std::expected<const SimulatedCarrier*, application::TunerError> tune(const domain::Multiplex& multiplex)
    {
        return air_->tune(index_, id_, multiplex);
    }

    /// @brief Gives the device up, if this hold holds it.
    void release() noexcept { air_->release(index_, id_); }

private:
    [[nodiscard]] static std::shared_ptr<SimulatedAir> present(std::shared_ptr<SimulatedAir> air)
    {
        QVN_EXPECTS(air != nullptr);
        return air;
    }

    std::shared_ptr<SimulatedAir> air_;
    std::size_t index_;
    HolderId id_;
};

} // namespace qvn::adapters