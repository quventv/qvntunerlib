#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

#include "application/diagnostics_slot.hpp"
#include "application/recording_leases.hpp"
#include "application/tuner.hpp"

namespace qvn::application {

/// @brief Words what happens to receptions, their readers and recording leases, each at its level; a lease identifier is never written.
class StreamLog final {
public:
    /// @brief Sends the lines written from now on to a port.
    /// @param diagnostics The port; it outlives the log.
    void use(Diagnostics& diagnostics) noexcept { slot_.use(diagnostics); }

    /// @brief Drops the lines written from now on.
    void silence() noexcept { slot_.silence(); }

    /// @brief Writes that a reception started for a viewer who still waits for it.
    /// @param tuner The tuner.
    void reception_started(std::size_t tuner) const noexcept { slot_.port().info(reception, "The reception of tuner {} started.", tuner); }

    /// @brief Writes that a reception started after its viewer had gone.
    /// @param tuner The tuner.
    void reception_unwanted(std::size_t tuner) const noexcept
    {
        slot_.port().info(reception, "The reception of tuner {} started after its viewer had left, and is stopped.", tuner);
    }

    /// @brief Writes that a tuner refused to start a reception: at Info for silence, a busy tuner or a cancellation, at Warning otherwise.
    /// @param tuner The tuner.
    /// @param reason The refusal.
    void reception_refused(std::size_t tuner, TunerError reason) const noexcept
    {
        const bool expected = reason == TunerError::no_signal || reason == TunerError::busy || reason == TunerError::cancelled;
        slot_.port().say(expected ? DiagnosticLevel::info : DiagnosticLevel::warning, reception, "The reception of tuner {} did not start: {}.", tuner, code_of(reason));
    }

    /// @brief Writes that the start of a reception threw.
    /// @param tuner The tuner.
    void reception_threw(std::size_t tuner) const noexcept { slot_.port().error(reception, "The reception of tuner {} threw while it was starting.", tuner); }

    /// @brief Writes that a recording asked for a channel the line-up does not hold.
    /// @param channel The number asked for.
    void unknown_channel(std::uint32_t channel) const noexcept
    {
        slot_.port().warning(lease, "A recording asked for channel {}, which the line-up does not hold.", channel);
    }

    /// @brief Writes that a recording found every tuner taken.
    /// @param channel The channel of the recording.
    void no_tuner_free(std::uint32_t channel) const noexcept { slot_.port().warning(lease, "A recording of channel {} was refused: no tuner is free.", channel); }

    /// @brief Writes that a fault kept a recording from getting a lease.
    /// @param channel The channel of the recording.
    /// @param cause What failed.
    void lease_failed(std::uint32_t channel, std::string_view cause) const noexcept
    {
        slot_.port().error(lease, "A recording of channel {} got no tuner lease: {}.", channel, cause);
    }

    /// @brief Writes that a recording holds a tuner.
    /// @param info The lease.
    void lease_taken(const RecordingLease& info) const noexcept { slot_.port().info(lease, "Tuner {} was taken for a recording of channel {}.", info.tuner, info.channel); }

    /// @brief Writes that a recording gave its tuner back.
    /// @param info The lease.
    void lease_released(const RecordingLease& info) const noexcept { slot_.port().info(lease, "The recording of channel {} released tuner {}.", info.channel, info.tuner); }

    /// @brief Writes that a lease ran out with no recording reading it.
    /// @param info The lease.
    void lease_expired(const RecordingLease& info) const noexcept
    {
        slot_.port().warning(lease, "The recording lease of channel {} on tuner {} expired with nobody reading it.", info.channel, info.tuner);
    }

    /// @brief Writes that a reader of a channel, a viewer or a teletext session, was cut off for reading too slowly.
    /// @param channel The channel it read.
    void reader_cut_off(std::uint32_t channel) const noexcept { slot_.port().warning(reader, "A reader of channel {} read too slowly and was cut off.", channel); }

    /// @brief Writes that a recording was cut off for reading too slowly.
    /// @param channel The channel it records.
    void recording_cut_off(std::uint32_t channel) const noexcept
    {
        slot_.port().warning(reader, "The recording of channel {} read too slowly and was cut off, so part of it is missing.", channel);
    }

    /// @brief Writes that a reader of a whole carrier was cut off for reading too slowly.
    /// @param tuner The tuner of the carrier.
    void carrier_reader_cut_off(std::size_t tuner) const noexcept
    {
        slot_.port().warning(reader, "A reader of the whole carrier on tuner {} read too slowly and was cut off.", tuner);
    }

private:
    /// @brief The site of the lines about readers.
    static constexpr std::string_view reader = "streams.reader";
    /// @brief The site of the lines about receptions.
    static constexpr std::string_view reception = "streams.reception";
    /// @brief The site of the lines about recording leases.
    static constexpr std::string_view lease = "recordings.lease";

    /// @brief The port the lines go to, silent until one is given.
    DiagnosticsSlot slot_;
};

} // namespace qvn::application
