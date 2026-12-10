#pragma once

#include <cstddef>
#include <cstdint>

namespace qvn::domain {

/// @brief The size in bytes of an MPEG transport packet.
inline constexpr std::size_t transport_packet_size = 188;

/// @brief The first byte of every transport packet.
inline constexpr std::uint8_t transport_sync_byte = 0x47;

} // namespace qvn::domain
