#pragma once

#include <array>
#include <cstdint>

namespace qvn::adapters {

/// @brief The channel widths of a terrestrial carrier that a SAT>IP server and a USB bridge tune, in hertz.
inline constexpr std::array<std::uint32_t, 6> terrestrial_widths_hertz{1'712'000, 5'000'000, 6'000'000, 7'000'000, 8'000'000, 10'000'000};

/// @brief The highest centre frequency of a terrestrial or cable carrier that those tuners accept, in hertz.
inline constexpr std::uint64_t highest_terrestrial_hertz = 1'002'000'000;

} // namespace qvn::adapters