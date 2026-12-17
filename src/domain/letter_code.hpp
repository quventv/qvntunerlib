#pragma once

#include <algorithm>
#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <string>
#include <string_view>
#include <utility>

#include "domain/contract.hpp"

namespace qvn::domain {

/// @brief Names why a text is not a code of three letters.
enum class LetterCodeError {
    /// @brief The text is not three characters long (or empty, where the code may be absent).
    length,
    /// @brief A character is not a letter of the alphabet of the code.
    letters,
};

/// @brief Gets the stable name of a refusal.
/// @param error The refusal.
/// @return The name, such as `letters`.
[[nodiscard]] constexpr std::string_view code_of(LetterCodeError error) noexcept
{
    switch (error) {
    case LetterCodeError::length: return "length";
    case LetterCodeError::letters: return "letters";
    }
    std::unreachable();
}

/// @brief The alphabet of a code that is always present: three capital letters.
struct UpperLetters {
    /// @brief The first letter of the alphabet.
    static constexpr char first = 'A';
    /// @brief The last letter of the alphabet.
    static constexpr char last = 'Z';
    /// @brief Whether the code may be absent.
    static constexpr bool may_be_empty = false;
};

/// @brief The alphabet of a code that may be absent: three lower case letters, or none.
struct LowerLetters {
    /// @brief The first letter of the alphabet.
    static constexpr char first = 'a';
    /// @brief The last letter of the alphabet.
    static constexpr char last = 'z';
    /// @brief Whether the code may be absent.
    static constexpr bool may_be_empty = true;
};

/// @brief Names the properties an alphabet of a letter code states.
template <typename Alphabet>
concept LetterAlphabet = requires {
    { Alphabet::first } -> std::convertible_to<char>;
    { Alphabet::last } -> std::convertible_to<char>;
    { Alphabet::may_be_empty } -> std::convertible_to<bool>;
};

/// @brief Names a type that reads a code from the text of outside the program, as `CountryCode` and `LanguageCode` do.
template <typename Code>
concept LetterCodeType = requires(std::string_view text) {
    { Code::from(text) } -> std::same_as<std::expected<Code, LetterCodeError>>;
};

/// @brief Holds a code of three letters of one alphabet, such as a country or a language.
/// @details Whatever arrives from outside the program (a file, the bridge, a descriptor) is made by `from`, which refuses what is
/// not a code; a literal in the program is made by the constructor, whose precondition a violation of is a programming error. A
/// value of this type is therefore always a code, and nothing else checks it again.
/// @tparam Alphabet The letters the code may hold, and whether it may be absent.
template <LetterAlphabet Alphabet>
class ThreeLetterCode final {
public:
    /// @brief The number of letters of a code that is present.
    static constexpr std::size_t length = 3;

    /// @brief Makes an absent code; only an alphabet that allows it has this.
    constexpr ThreeLetterCode() noexcept requires(Alphabet::may_be_empty) = default;

    /// @brief Makes a code from a literal of the program.
    /// @tparam Size The size of the literal with its terminator.
    /// @param literal The literal; three letters of the alphabet, or empty where the code may be absent.
    template <std::size_t Size>
    ThreeLetterCode(const char (&literal)[Size])
    {
        const auto made = from(std::string_view(literal, Size - 1));
        QVN_EXPECTS(made.has_value());
        *this = *made;
    }

    /// @brief Reads a code that came from outside the program.
    /// @param text The text.
    /// @return The code, or why the text is not one; an empty text is an absent code for an alphabet that allows it.
    [[nodiscard]] static constexpr std::expected<ThreeLetterCode, LetterCodeError> from(std::string_view text) noexcept
    {
        if (text.empty() && !Alphabet::may_be_empty) { return std::unexpected(LetterCodeError::length); }
        if (!text.empty() && text.size() != length) { return std::unexpected(LetterCodeError::length); }
        if (!std::ranges::all_of(text, [](char each) { return each >= Alphabet::first && each <= Alphabet::last; })) {
            return std::unexpected(LetterCodeError::letters);
        }
        return ThreeLetterCode(Checked{}, text);
    }

    /// @brief Gets the letters.
    /// @return The three letters, or nothing for an absent code; valid as long as this object.
    [[nodiscard]] constexpr std::string_view view() const noexcept { return {letters_.data(), size_}; }

    /// @brief Copies the letters into a string.
    /// @return The letters as text, for a caller that builds text from them.
    [[nodiscard]] std::string text() const { return std::string(view()); }

    /// @brief Tells whether the code is absent.
    /// @return True when it holds no letter.
    [[nodiscard]] constexpr bool empty() const noexcept { return size_ == 0; }

    /// @brief Compares two codes by their letters.
    /// @return `true` if both hold the same letters; otherwise, `false`.
    [[nodiscard]] friend constexpr bool operator==(const ThreeLetterCode&, const ThreeLetterCode&) noexcept = default;

    /// @brief Compares a code with a text.
    /// @param code The code.
    /// @param text The text, such as a literal.
    /// @return True when the letters are the text.
    [[nodiscard]] friend constexpr bool operator==(const ThreeLetterCode& code, const char* text) noexcept { return code.view() == text; }

private:
    /// @brief Marks a constructor that takes text already checked.
    struct Checked {};

    /// @brief Holds letters already checked.
    /// @param text The letters, or none.
    constexpr ThreeLetterCode(Checked, std::string_view text) noexcept : size_(static_cast<std::uint8_t>(text.size()))
    {
        std::ranges::copy(text, letters_.begin());
    }

    /// @brief The letters.
    std::array<char, length> letters_{};
    /// @brief How many letters the code holds: three, or none for an absent code.
    std::uint8_t size_ = 0;
};

/// @brief An ISO 3166 country code of three capital letters.
using CountryCode = ThreeLetterCode<UpperLetters>;

/// @brief An ISO 639-2 language code of three lower case letters, or none.
using LanguageCode = ThreeLetterCode<LowerLetters>;

} // namespace qvn::domain
