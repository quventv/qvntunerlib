#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <string_view>

#include "application/decimal_text.hpp"

namespace qvn::application {

/// @brief Names why a text is not a channel number.
enum class ChannelNumberError {
    /// @brief The text is empty, longer than ten characters or not made of digits alone.
    digits,
    /// @brief The number is zero or does not fit thirty-two bits.
    range,
};

/// @brief A channel number as a path of the native interface writes it: from 1 to 4294967295, in at most ten digits.
class ChannelNumber final {
public:
    /// @brief The most characters of the text; a longer one is refused even when the zeros in front of it leave a number.
    static constexpr std::size_t most_digits = 10;

    /// @brief Reads a channel number from the text of a path.
    /// @param text The text after the prefix of the route.
    /// @return The number, or why the text is none.
    [[nodiscard]] static std::expected<ChannelNumber, ChannelNumberError> from_text(std::string_view text) noexcept
    {
        if (text.size() > most_digits) { return std::unexpected(ChannelNumberError::digits); }
        const auto number = DecimalText(text).as<std::uint32_t>();
        if (!number) { return std::unexpected(number.error() == DecimalError::range ? ChannelNumberError::range : ChannelNumberError::digits); }
        if (*number == 0) { return std::unexpected(ChannelNumberError::range); }
        return ChannelNumber(*number);
    }

    /// @brief Gets the number.
    /// @return A number from 1 to 4294967295.
    [[nodiscard]] constexpr std::uint32_t value() const noexcept { return value_; }

private:
    /// @brief Holds a number already checked.
    /// @param value The number.
    explicit constexpr ChannelNumber(std::uint32_t value) noexcept : value_(value) {}

    std::uint32_t value_;
};

} // namespace qvn::application
