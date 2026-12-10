#pragma once

#include <charconv>
#include <concepts>
#include <expected>
#include <memory>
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

/// @brief Views a text that should hold one non-negative decimal number.
class DecimalText final {
public:
    /// @brief Makes a view of a text.
    /// @param text The digits, with no sign, space or suffix; it must outlive the view.
    explicit constexpr DecimalText(std::string_view text) noexcept : text_(text) {}

    /// @brief Reads the whole text as a number.
    /// @tparam Integer The type of the number.
    /// @return The number, or the reason the text was refused.
    template <std::integral Integer>
    [[nodiscard]] std::expected<Integer, DecimalError> as() const noexcept
    {
        if (text_.empty() || text_.front() < '0' || text_.front() > '9') {
            return std::unexpected(DecimalError::syntax);
        }
        Integer parsed{};
        const char* const end = std::to_address(text_.end());
        const auto [last, error] = std::from_chars(std::to_address(text_.begin()), end, parsed);
        if (error == std::errc::result_out_of_range) {
            return std::unexpected(DecimalError::range);
        }
        if (error != std::errc{} || last != end) {
            return std::unexpected(DecimalError::syntax);
        }
        return parsed;
    }

private:
    std::string_view text_;
};

} // namespace qvn::application
