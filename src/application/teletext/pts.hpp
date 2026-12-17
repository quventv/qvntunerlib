#pragma once

#include <cstdint>

namespace qvn::application::teletext {

/// @brief A presentation time stamp: a count of ticks of a 90 kHz clock in 33 bits, which wraps.
class Pts final {
public:
    /// @brief The number of values a time stamp takes: 33 bits.
    static constexpr std::uint64_t range = 1ULL << 33;

    /// @brief Makes a time stamp.
    /// @param ticks The ticks; a value past the range wraps.
    constexpr explicit Pts(std::uint64_t ticks) noexcept : ticks_(ticks % range) {}

    /// @brief Gets the ticks.
    /// @return A value below `range`.
    [[nodiscard]] constexpr std::uint64_t ticks() const noexcept { return ticks_; }

    /// @brief Counts the ticks from an earlier time stamp to this one, across a wrap of the counter.
    /// @param earlier The earlier stamp. One that is in fact later is taken as almost a full turn earlier.
    /// @return The ticks, below `range`.
    [[nodiscard]] constexpr std::uint64_t since(Pts earlier) const noexcept { return (ticks_ + range - earlier.ticks_) % range; }

    /// @brief Compares two time stamps.
    /// @return `true` if both hold the same ticks.
    [[nodiscard]] friend constexpr bool operator==(Pts, Pts) noexcept = default;

private:
    /// @brief The ticks, below `range`.
    std::uint64_t ticks_;
};

} // namespace qvn::application::teletext