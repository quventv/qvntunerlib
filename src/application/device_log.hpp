#pragma once

#include <cstddef>

#include "application/device_roster.hpp"
#include "application/diagnostics_slot.hpp"
#include "application/tuner.hpp"

namespace qvn::application {

/// @brief Words what happens to the tuner devices of a machine, each at its level.
class DeviceLog final {
public:
    /// @brief Sends the lines written from now on to a port.
    /// @param diagnostics The port; it outlives the log.
    void use(Diagnostics& diagnostics) noexcept { slot_.use(diagnostics); }

    /// @brief Writes that the machine could not be listed, at Warning the first time of a run and at Debug after it.
    /// @param reason Why the machine could not be listed.
    /// @param again Whether the listing before this one failed too.
    void listing_failed(TunerError reason, bool again) const noexcept
    {
        slot_.port().say(again ? DiagnosticLevel::debug : DiagnosticLevel::warning, "devices.listing",
            "The tuner devices of this machine could not be listed: {}.", code_of(reason));
    }

    /// @brief Writes that the machine answers again after a failure.
    void listing_recovered() const noexcept { slot_.port().info("devices.listing", "The tuner devices of this machine are listed again."); }

    /// @brief Writes how many devices the first listing found.
    /// @param count The devices listed.
    void first_listing(std::size_t count) const noexcept { slot_.port().info("devices.listing", "{} tuner devices are listed on this machine.", count); }

    /// @brief Writes that a device came or went after the first listing.
    /// @param update The change of the roster.
    void changed(const DeviceRoster::Update& update) const noexcept
    {
        switch (update.change) {
        case DeviceRoster::Change::added: slot_.port().info("devices.change", "Tuner device {} is connected.", update.ordinal); return;
        case DeviceRoster::Change::removed: slot_.port().warning("devices.change", "Tuner device {} is no longer connected.", update.ordinal); return;
        }
    }

private:
    DiagnosticsSlot slot_;
};

} // namespace qvn::application
