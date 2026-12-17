#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <span>

#include "application/transport_aligner.hpp"
#include "domain/packet_id.hpp"
#include "domain/transport_packet.hpp"

namespace qvn::application {

/// @brief What a stream has delivered: its bytes, the packets whose continuity counter did not follow and those flagged as errors.
struct StreamCounts {
    /// @brief The bytes delivered.
    std::uint64_t bytes = 0;
    /// @brief The continuity errors found.
    std::uint64_t continuity_errors = 0;
    /// @brief The packets delivered with the transport error indicator set, which a demodulator sets on a packet it could not correct.
    std::uint64_t flagged_packets = 0;
};

/// @brief Counts the bytes of a transport stream, the errors of its continuity counters and the packets flagged as errors.
/// @details A packet with a payload and a packet identifier other than the null one is checked against the last one of its identifier:
/// the counter must advance by one modulo sixteen, and a single repeat of a packet is allowed. A packet with a transport error is
/// counted as flagged and not checked, since its header cannot be trusted, and neither is the first packet of an identifier or one whose
/// adaptation field states a discontinuity. One thread feeds a counter; any thread may read the counts.
class StreamCounters final {
public:
    /// @brief Takes in bytes of the stream.
    /// @param bytes The bytes, in any cut: a packet that spans two calls is checked when it is complete, and bytes out of sync are skipped.
    void feed(std::span<const std::uint8_t> bytes)
    {
        bytes_.fetch_add(bytes.size(), std::memory_order_relaxed);
        auto check = [this](std::span<const std::uint8_t> packet) { check_packet(packet); };
        aligner_.feed(bytes, check);
    }

    /// @brief Reads what has been counted.
    /// @return The counts.
    [[nodiscard]] StreamCounts counts() const noexcept
    {
        return {bytes_.load(std::memory_order_relaxed), errors_.load(std::memory_order_relaxed), flagged_.load(std::memory_order_relaxed)};
    }

private:
    /// @brief The bit of the state of an identifier that says a packet of it was seen.
    static constexpr std::uint8_t seen_bit = 0x80;
    /// @brief The bit that says the last packet of the identifier repeated the one before it.
    static constexpr std::uint8_t repeated_bit = 0x40;
    /// @brief The packet identifiers there are.
    static constexpr std::size_t identifiers = domain::PacketId::limit;

    /// @brief Checks the continuity counter of one whole packet against the last one of its identifier.
    /// @param packet The packet.
    void check_packet(std::span<const std::uint8_t> packet)
    {
        const std::span<const std::uint8_t, domain::transport_packet_size> whole(packet);
        const auto header = domain::TransportPacketHeader::parse(whole);
        if (!header) { return; }
        if (header->transport_error()) {
            flagged_.fetch_add(1, std::memory_order_relaxed);
            return;
        }
        if (!header->has_payload() || header->pid() == domain::null_packet_pid) { return; }
        std::uint8_t& state = states_[header->pid()];
        const std::uint8_t counter = header->continuity_counter();
        if ((state & seen_bit) == 0) {
            state = static_cast<std::uint8_t>(seen_bit | counter);
            return;
        }
        const std::uint8_t last = state & domain::continuity_counter_mask;
        if (header->announces_discontinuity(whole)) {
            state = static_cast<std::uint8_t>(seen_bit | counter);
            return;
        }
        if (counter == last) {
            if ((state & repeated_bit) != 0) { errors_.fetch_add(1, std::memory_order_relaxed); }
            state |= repeated_bit;
            return;
        }
        if (counter != ((last + 1) & domain::continuity_counter_mask)) { errors_.fetch_add(1, std::memory_order_relaxed); }
        state = static_cast<std::uint8_t>(seen_bit | counter);
    }

    /// @brief Cuts the bytes into whole packets.
    TransportAligner aligner_;
    /// @brief The last counter of each identifier, with the seen and repeated bits.
    std::array<std::uint8_t, identifiers> states_{};
    /// @brief The bytes delivered.
    std::atomic<std::uint64_t> bytes_{0};
    /// @brief The continuity errors found.
    std::atomic<std::uint64_t> errors_{0};
    /// @brief The packets flagged as errors.
    std::atomic<std::uint64_t> flagged_{0};
};

} // namespace qvn::application
