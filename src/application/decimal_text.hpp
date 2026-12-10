#pragma once

#include <charconv>
#include <concepts>
#include <expected>
#include <string_view>
#include <system_error>

namespace qvn::application {

/// @brief Names why a decimal number was refused.
enum class DecimalError {
    /// @brief The text is empty, does not start with a digit, or holds anything but digits.
    syntax,
    /// @brief The number does not fit the requested type.
    range,
};

/// @brief Reads a whole text as one non-negative decimal number.
/// @tparam Integer The type of the number.
/// @param text The digits, with no sign, space or suffix.
/// @return The number, or the reason the text was refused.
template <std::integral Integer>
[[nodiscard]] std::expected<Integer, DecimalError> read_decimal(std::string_view text) noexcept
{
    if (text.empty() || text.front() < '0' || text.front() > '9') {
        return std::unexpected(DecimalError::syntax);
    }
    Integer parsed{};
    const auto [last, error] = std::from_chars(text.data(), text.data() + text.size(), parsed);
    if (error == std::errc::result_out_of_range) {
        return std::unexpected(DecimalError::range);
    }
    if (error != std::errc{} || last != text.data() + text.size()) {
        return std::unexpected(DecimalError::syntax);
    }
    return parsed;
}

} // namespace qvn::application
