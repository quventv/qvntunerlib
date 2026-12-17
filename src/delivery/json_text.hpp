#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace qvn::delivery {

/// @brief Writes text as a JSON string.
class JsonText final {
public:
    /// @brief The JSON word for an absent value.
    static constexpr std::string_view null = "null";

    /// @brief Quotes text.
    /// @param text The text, potentially containing invalid UTF-8.
    /// @return The quoted and escaped text, replacing invalid UTF-8 with U+FFFD.
    [[nodiscard]] std::string quoted(std::string_view text) const;

    /// @brief Writes a flag that may be unknown.
    /// @param value The flag, or nothing when it is not known.
    /// @return `true`, `false` or `null`.
    [[nodiscard]] std::string flag(std::optional<bool> value) const { return value ? (*value ? "true" : "false") : std::string(null); }

    /// @brief Writes a number that may be unknown.
    /// @param value The number, or nothing when it is not known.
    /// @return The number in decimal, or `null`.
    [[nodiscard]] std::string number(std::optional<std::int64_t> value) const { return value ? std::to_string(*value) : std::string(null); }
};

/// @brief Writes a JSON array from elements that are already JSON.
class JsonArray final {
public:
    /// @brief Appends an element.
    /// @param element The element, written as JSON; never empty.
    void add(std::string_view element)
    {
        if (text_.size() > 1) { text_ += ','; }
        text_ += element;
    }

    /// @brief Closes the array and gives its text.
    /// @return The array, which is `[]` when nothing was added.
    [[nodiscard]] std::string close() &&
    {
        text_ += ']';
        return std::move(text_);
    }

private:
    /// @brief The text written so far, from the opening bracket.
    std::string text_ = "[";
};

} // namespace qvn::delivery