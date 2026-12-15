#pragma once

#include <chrono>
#include <utility>
#include <cstdint>
#include <expected>
#include <memory>
#include <string_view>
#include <vector>

#include "application/component_pick.hpp"
#include "application/packet_fan_out.hpp"

namespace qvn::application {

/// @brief Names why a channel was not opened.
enum class ChannelOpenError {
    /// @brief The line-up holds no channel of that number.
    unknown_channel,
    /// @brief Every tuner is held on another multiplex.
    tuner_busy,
    /// @brief The tuner did not lock to the multiplex of the channel.
    no_signal,
    /// @brief The tuner failed for a reason this build does not name.
    failed,
    /// @brief The lease is absent, released or expired.
    lease_unknown,
    /// @brief The lease holds a different channel.
    lease_channel_mismatch,
    /// @brief The host does not offer recording leases.
    recording_disabled,
    /// @brief This carrier requires a physical layer pipe.
    plp_required,
    /// @brief The device cannot select the requested pipe.
    plp_unsupported,
    /// @brief The opening operation was cancelled.
    cancelled,
    /// @brief The tuner was removed or lost before it locked.
    tuner_gone,
};

/// @brief Gets the stable code of a channel refusal.
/// @param error The refusal.
/// @return A lowercase, dot-separated code.
[[nodiscard]] constexpr std::string_view code_of(ChannelOpenError error) noexcept
{
    switch (error) {
    case ChannelOpenError::unknown_channel:
        return "channel.unknown";
    case ChannelOpenError::tuner_busy:
        return "tuner.busy";
    case ChannelOpenError::no_signal:
        return "tuner.no_signal";
    case ChannelOpenError::lease_unknown:
        return "lease.unknown";
    case ChannelOpenError::lease_channel_mismatch:
        return "lease.channel_mismatch";
    case ChannelOpenError::recording_disabled:
        return "recording.disabled";
    case ChannelOpenError::plp_required:
        return "tuner.plp_required";
    case ChannelOpenError::plp_unsupported:
        return "tuner.plp_unsupported";
    case ChannelOpenError::cancelled:
        return "tuner.cancelled";
    case ChannelOpenError::failed:
        return "tuner.failed";
    case ChannelOpenError::tuner_gone:
        return "tuner.gone";
    }
    std::unreachable();
}

/// @brief A viewer's channel stream; destruction releases its tuner claim.
/// @details `read_into` and `interrupt` have a default so that an implementation that has not been given them keeps working: the
/// default of `read_into` goes through `read`, which allocates a buffer for every read, and the default of `interrupt` does
/// nothing. They are a way across, not a way to stay: the stream the tuners serve overrides both, and a case of the tests reads it
/// for the length of a sequence of reads without an allocation. The stream of the SAT>IP C interface overrides `read` alone.
class ChannelStream {
public:
    virtual ~ChannelStream() = default;
    ChannelStream(const ChannelStream&) = delete;
    ChannelStream& operator=(const ChannelStream&) = delete;

    /// @brief Reads the next bytes of the channel's single-program transport stream.
    /// @param wait The longest wait.
    /// @return The bytes, or why none came.
    [[nodiscard]] virtual std::expected<std::vector<std::uint8_t>, StreamEnd> read(std::chrono::milliseconds wait) = 0;

    /// @brief Reads the next bytes into a buffer the caller keeps, so that a steady stream makes no allocation.
    /// @param bytes Receives the bytes; what it held is dropped, its capacity is kept or exchanged for one that is as large.
    /// @param wait The longest wait.
    /// @return Nothing, or why none came; `StreamEnd::idle` leaves `bytes` empty.
    [[nodiscard]] virtual std::expected<void, StreamEnd> read_into(std::vector<std::uint8_t>& bytes, std::chrono::milliseconds wait)
    {
        auto read_bytes = read(wait);
        if (!read_bytes) {
            bytes.clear();
            return std::unexpected(read_bytes.error());
        }
        bytes = std::move(*read_bytes);
        return {};
    }

    /// @brief Ends the stream for its readers: a read that waits returns, and this read and every later one gives
    /// `StreamEnd::source_ended`.
    /// @details It may be called from another thread than the one that reads, and must not overlap the destruction of the stream.
    virtual void interrupt() noexcept {}

    /// @brief Lists the components the stream delivers now.
    /// @details The default, for a stream that does not read the programme map, lists none.
    /// @return The components that the picks the stream was opened with keep, in the order of the programme map, or none until the map has been read.
    [[nodiscard]] virtual std::vector<ListedComponent> components() const { return {}; }

protected:
    ChannelStream() = default;
};

/// @brief Opens the stream of a channel of the line-up.
class ChannelStreams {
public:
    virtual ~ChannelStreams() = default;

    /// @brief Opens a channel for one viewer.
    /// @param number The number the line-up gives the channel.
    /// @return The stream, or why the channel was not opened.
    [[nodiscard]] virtual std::expected<std::unique_ptr<ChannelStream>, ChannelOpenError> open(std::uint32_t number) = 0;

    /// @brief Opens a channel for one viewer with only the components that picks keep.
    /// @details The default serves a source that cannot filter: it opens the channel when the picks keep everything and refuses
    /// `ChannelOpenError::failed` otherwise.
    /// @param number The number the line-up gives the channel.
    /// @param picks What to keep.
    /// @return The stream, or why the channel was not opened.
    [[nodiscard]] virtual std::expected<std::unique_ptr<ChannelStream>, ChannelOpenError> open_selected(std::uint32_t number, const ComponentPicks& picks)
    {
        if (!picks.all()) { return std::unexpected(ChannelOpenError::failed); }
        return open(number);
    }

protected:
    ChannelStreams() = default;
    ChannelStreams(const ChannelStreams&) = default;
    ChannelStreams& operator=(const ChannelStreams&) = default;
};

} // namespace qvn::application
