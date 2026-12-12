#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

#include "domain/transport_packet.hpp"

namespace qvn::adapters {

/// @brief Checks packet boundaries at a transport input.
class PacketBatch final {
public:
    /// @brief The size in bytes of an MPEG transport packet.
    static constexpr std::size_t packet_size = domain::transport_packet_size;
    /// @brief The packets one read of a transport source asks for.
    static constexpr std::size_t read_packets = 512;
    /// @brief The bytes one read of a transport source asks for.
    static constexpr std::size_t read_bytes = packet_size * read_packets;

    /// @brief Determines whether a batch contains whole, aligned transport packets.
    /// @param bytes The bytes received.
    /// @return True for an empty batch or a whole batch with a sync byte at each boundary.
    [[nodiscard]] bool aligned(std::span<const std::uint8_t> bytes) const noexcept;
};

} // namespace qvn::adapters
