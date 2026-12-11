#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <span>

#include "application/transport_aligner.hpp"
#include "domain/transport_packet.hpp"

namespace qvn::application {

/// @brief What a stream has delivered: its bytes, and the packets whose continuity counter did not follow.
struct StreamCounts {
    /// @brief The bytes delivered.
    std::uint64_t bytes = 0;
    /// @brief The continuity errors found.
    std::uint64_t continuity_errors = 0;
};

/// @brief Counts the bytes of a transport stream and the errors of its continuity counters.
/// @details A packet with a payload and a packet identifier other than the null one is checked against the last one of its identifier:
/// the counter must advance by one modulo sixteen, and a single repeat of a packet is allowed. A packet with a transport error is
/// not checked, since its header cannot be trusted, and neither is the first packet of an identifier or one whose adaptation field
/// states a discontinuity. One thread feeds a counter; any thread may read the counts.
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
        return {bytes_.load(std::memory_order_relaxed), errors_.load(std::memory_order_relaxed)};
    }

private:
    static constexpr std::uint8_t seen_bit = 0x80;
    static constexpr std::uint8_t repeated_bit = 0x40;
    static constexpr std::uint8_t counter_mask = 0x0F;
    static constexpr std::size_t identifiers = std::size_t{1} << 13;

    void check_packet(std::span<const std::uint8_t> packet)
    {
        const auto header = domain::TransportPacketHeader::parse(std::span<const std::uint8_t, domain::transport_packet_size>(packet));
        if (!header || header->transport_error() || !header->has_payload() || header->pid() == domain::null_packet_pid) { return; }
        std::uint8_t& state = states_[header->pid()];
        const std::uint8_t counter = header->continuity_counter();
        if ((state & seen_bit) == 0) {
            state = static_cast<std::uint8_t>(seen_bit | counter);
            return;
        }
        const std::uint8_t last = state & counter_mask;
        if (announces_discontinuity(*header, packet)) {
            state = static_cast<std::uint8_t>(seen_bit | counter);
            return;
        }
        if (counter == last) {
            if ((state & repeated_bit) != 0) { errors_.fetch_add(1, std::memory_order_relaxed); }
            state |= repeated_bit;
            return;
        }
        if (counter != ((last + 1) & counter_mask)) { errors_.fetch_add(1, std::memory_order_relaxed); }
        state = static_cast<std::uint8_t>(seen_bit | counter);
    }

    [[nodiscard]] static bool announces_discontinuity(const domain::TransportPacketHeader& header, std::span<const std::uint8_t> packet) noexcept
    {
        constexpr std::size_t length_at = domain::transport_header_size;
        constexpr std::size_t flags_at = domain::transport_header_size + 1;
        return header.has_adaptation_field() && packet[length_at] > 0 && (packet[flags_at] & 0x80) != 0;
    }

    TransportAligner aligner_;
    std::array<std::uint8_t, identifiers> states_{};
    std::atomic<std::uint64_t> bytes_{0};
    std::atomic<std::uint64_t> errors_{0};
};

} // namespace qvn::application
