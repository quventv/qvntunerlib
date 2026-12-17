#pragma once

#include <cstdint>
#include <expected>

#include "domain/contract.hpp"
#include "domain/value_error.hpp"

namespace qvn::domain {

/// @brief A packet identifier of a transport stream: thirteen bits, so below 0x2000.
/// @details What arrives from outside the program is made by `from`, which refuses a value past the limit; a value the program
/// knows (a literal, a number a table of thirteen bits gave) is made by the constructor, whose precondition a violation of is a
/// programming error.
class PacketId final {
public:
    /// @brief The first value that is no packet identifier.
    static constexpr std::uint16_t limit = 0x2000;

    /// @brief Makes an identifier from a value the program knows to be one.
    /// @param value The value; it is below the limit.
    PacketId(std::uint16_t value) : value_(value) { QVN_EXPECTS(value < limit); }

    /// @brief Reads an identifier that came from outside the program.
    /// @param value The value.
    /// @return The identifier, or `above_range` when the value reaches the limit.
    [[nodiscard]] static constexpr std::expected<PacketId, ValueError> from(std::uint64_t value) noexcept
    {
        if (value >= limit) { return std::unexpected(ValueError::above_range); }
        return PacketId(Checked{}, static_cast<std::uint16_t>(value));
    }

    /// @brief Gets the number.
    /// @return The identifier, below the limit.
    [[nodiscard]] constexpr std::uint16_t value() const noexcept { return value_; }

    /// @brief Compares two identifiers by number.
    /// @return `true` if both hold the same number; otherwise, `false`.
    [[nodiscard]] friend constexpr bool operator==(const PacketId&, const PacketId&) noexcept = default;

private:
    /// @brief Marks a constructor that takes a value already checked.
    struct Checked {};

    /// @brief Holds a value already checked.
    /// @param value The value, below the limit.
    constexpr PacketId(Checked, std::uint16_t value) noexcept : value_(value) {}

    /// @brief The number.
    std::uint16_t value_;
};

} // namespace qvn::domain
