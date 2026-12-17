#pragma once

#include <cstdint>
#include <expected>

#include "domain/contract.hpp"
#include "domain/value_error.hpp"

namespace qvn::domain {

/// @brief A teletext page number as a viewer types it: from 100 to 899.
/// @details What arrives from outside the program is made by `from`; a value the program knows is made by the constructor, whose
/// precondition a violation of is a programming error.
class TeletextPage final {
public:
    /// @brief The first page.
    static constexpr std::uint16_t first = 100;
    /// @brief The last page.
    static constexpr std::uint16_t last = 899;

    /// @brief Makes a page from a value the program knows to be one.
    /// @param value The value; from 100 to 899.
    TeletextPage(std::uint16_t value) : value_(value) { QVN_EXPECTS(value >= first && value <= last); }

    /// @brief Reads a page that came from outside the program.
    /// @param value The value.
    /// @return The page, or why the value is none: `below_range` under 100, `above_range` over 899.
    [[nodiscard]] static constexpr std::expected<TeletextPage, ValueError> from(std::uint64_t value) noexcept
    {
        if (value < first) { return std::unexpected(ValueError::below_range); }
        if (value > last) { return std::unexpected(ValueError::above_range); }
        return TeletextPage(Checked{}, static_cast<std::uint16_t>(value));
    }

    /// @brief Gets the number.
    /// @return The page, from 100 to 899.
    [[nodiscard]] constexpr std::uint16_t value() const noexcept { return value_; }

    /// @brief Compares two pages by number.
    /// @return `true` if both hold the same number; otherwise, `false`.
    [[nodiscard]] friend constexpr bool operator==(const TeletextPage&, const TeletextPage&) noexcept = default;

private:
    /// @brief Marks a constructor that takes a value already checked.
    struct Checked {};

    /// @brief Holds a value already checked.
    /// @param value The value, from 100 to 899.
    constexpr TeletextPage(Checked, std::uint16_t value) noexcept : value_(value) {}

    /// @brief The number.
    std::uint16_t value_;
};

} // namespace qvn::domain
