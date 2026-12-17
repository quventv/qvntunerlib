#pragma once

#include <compare>
#include <cstdint>
#include <expected>

#include "domain/value_error.hpp"

namespace qvn::domain {

/// @brief Identifies a physical layer pipe of a DVB-T2 multiplex.
class Plp final {
public:
    /// @brief The highest identifier the standard admits.
    static constexpr int highest = 255;

    /// @brief Makes a pipe identifier from a number read outside the process.
    /// @param identifier The identifier, from 0 to 255.
    /// @return The identifier, or the refusal when it lies outside that range.
    [[nodiscard]] static constexpr std::expected<Plp, ValueError> from(int identifier) noexcept
    {
        if (identifier < 0) {
            return std::unexpected(ValueError::below_range);
        }
        if (identifier > highest) {
            return std::unexpected(ValueError::above_range);
        }
        return Plp(static_cast<std::uint8_t>(identifier));
    }

    /// @brief Gets the identifier.
    /// @return A number from 0 to 255.
    [[nodiscard]] constexpr std::uint8_t value() const noexcept { return value_; }

    /// @brief Orders two identifiers by their number.
    /// @return The ordering.
    [[nodiscard]] friend constexpr auto operator<=>(Plp, Plp) noexcept = default;

private:
    /// @brief Holds an identifier already checked.
    /// @param value The identifier.
    constexpr explicit Plp(std::uint8_t value) noexcept : value_(value) {}

    /// @brief The identifier.
    std::uint8_t value_;
};

} // namespace qvn::domain