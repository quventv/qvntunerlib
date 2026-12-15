#pragma once

/// @file
/// @brief Defines what holds the tuners: the use of each tuner, and the recording leases that claim them.

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace qvntuner {

/// @brief Tells what a tuner is used for at this moment.
enum class TunerUse {
    /// @brief Nobody holds the tuner.
    free,
    /// @brief One or more viewers read a channel on it.
    viewing,
    /// @brief A recording lease holds it. Viewers of the same multiplex may share it.
    recording,
    /// @brief A scan holds it.
    scanning,
    /// @brief The refresh of the guide holds it.
    refreshing,
    /// @brief A signal probe holds it, so that the antenna can be pointed.
    probing,
};

/// @brief Gets the code of a use in the documents of the HTTP interface.
/// @param use The use.
/// @return The code, with static storage; `unknown` for a value this version does not name.
[[nodiscard]] constexpr std::string_view code_of(TunerUse use) noexcept
{
    switch (use) {
    case TunerUse::free: return "free";
    case TunerUse::viewing: return "viewing";
    case TunerUse::recording: return "recording";
    case TunerUse::scanning: return "scanning";
    case TunerUse::refreshing: return "refreshing";
    case TunerUse::probing: return "probing";
    }
    return "unknown";
}

/// @brief Describes what holds one tuner and what has passed through it.
/// @details A use that is shared reads as the strongest holder, in the order `recording`, `viewing`: a tuner that records and
/// is also watched is `recording`. `scanning`, `refreshing` and `probing` hold a whole tuner and are never shared. The counters
/// start at zero when the tuner takes a multiplex and stay at the last value of that multiplex until the tuner takes another.
struct TunerOccupancy {
    /// @brief The zero-based index of the tuner, the one `SignalReading::tuner` and `RecordingLeaseInfo::tuner` use.
    std::size_t index = 0;
    /// @brief The position in the list `Session::devices` returns of the device the tuner is made on, or nothing when the
    /// backend does not say.
    std::optional<std::size_t> device{};
    /// @brief What holds the tuner.
    TunerUse use = TunerUse::free;
    /// @brief The number of the channel the tuner is on, or nothing when it is free or holds no channel.
    std::optional<std::uint32_t> channel{};
    /// @brief The viewers reading the multiplex of the tuner.
    std::size_t viewers = 0;
    /// @brief The recording leases holding the tuner.
    std::size_t leases = 0;
    /// @brief The bytes of transport stream the tuner has delivered for its current multiplex.
    std::uint64_t bytes = 0;
    /// @brief The continuity errors found in them: a packet with a payload whose counter does not follow the previous packet of
    /// its identifier, a repeat of one packet excepted. Packets of the null identifier are not counted.
    std::uint64_t continuity_errors = 0;
    /// @brief The packets among them that arrived with the transport error indicator set, which a demodulator sets on a packet it
    /// could not correct. They are delivered as they came and are not checked for continuity.
    std::uint64_t flagged_packets = 0;
};

/// @brief Describes a recording lease that is held.
/// @details The identifier is the capability to stream the recording, so it is given to whoever holds the token of the
/// device and to nobody else; events never carry it.
struct RecordingLeaseInfo {
    /// @brief The opaque identifier, valid within the session that made the lease.
    std::string id;
    /// @brief The number of the channel the lease holds.
    std::uint32_t channel = 0;
    /// @brief The zero-based index of the tuner the lease holds.
    std::size_t tuner = 0;
};

} // namespace qvntuner
