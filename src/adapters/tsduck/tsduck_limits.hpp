#pragma once

#include <cstdint>

namespace qvn::adapters {

/// @brief The most bytes of text a call or a callback of the TSDuck bridge hands over, as the C ABI states.
inline constexpr std::uint64_t tsduck_text_bytes = 1024ull * 1024ull;

/// @brief The most bytes of whole transport packets a call or a callback of the TSDuck bridge hands over, as the C ABI states.
inline constexpr std::uint64_t tsduck_packet_bytes = 128ull * 1024ull * 1024ull;

} // namespace qvn::adapters