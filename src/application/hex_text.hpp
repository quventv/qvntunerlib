#pragma once

#include <charconv>
#include <concepts>
#include <optional>
#include <string_view>
#include <system_error>

namespace qvn::application {

/// @brief Views a text that should hold one number in hexadecimal digits.
class HexText final {
public:
    /// @brief Makes a view of a text.
    /// @param text The digits, either case, with no prefix, sign or space; it must outlive the view.
    explicit constexpr HexText(std::string_view text) noexcept : text_(text) {}

    /// @brief Reads the whole text as a number.
    /// @tparam Integer The type of the number.
    /// @return The number, or nothing when the text is empty, holds anything but hexadecimal digits or does not fit the type.
    template <std::unsigned_integral Integer>
    [[nodiscard]] std::optional<Integer> as() const noexcept
    {
        if (text_.empty() || text_.front() == '+' || text_.front() == '-') { return std::nullopt; }
        Integer parsed{};
        const auto [last, error] = std::from_chars(text_.data(), text_.data() + text_.size(), parsed, 16);
        if (error != std::errc{} || last != text_.data() + text_.size()) { return std::nullopt; }
        return parsed;
    }

private:
    std::string_view text_;
};

} // namespace qvn::application