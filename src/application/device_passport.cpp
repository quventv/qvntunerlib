#include "application/device_passport.hpp"

#include <string>
#include <string_view>
#include <utility>

namespace qvn::application {

namespace {

/// @brief Tells whether a character ends the model name of a driver text.
/// @param each The character.
/// @return True for a path or brace character.
bool ends_name(unsigned char each) noexcept
{
    constexpr std::string_view enders = "\\/#{}:";
    return enders.contains(static_cast<char>(each));
}

/// @brief Tells whether a character may stay in a model name.
/// @param each The character.
/// @return True for a letter, a digit and `.-_+()`.
bool is_kept(unsigned char each) noexcept
{
    constexpr std::string_view punctuation = ".-_+()";
    return (each >= 'a' && each <= 'z') || (each >= 'A' && each <= 'Z') || (each >= '0' && each <= '9') ||
           punctuation.contains(static_cast<char>(each));
}

/// @brief Tells whether a character is a decimal digit.
/// @param each The character.
/// @return True for 0 to 9.
bool is_digit(char each) noexcept
{
    return each >= '0' && each <= '9';
}

/// @brief Keeps the characters of a driver text up to the first one that ends the model name.
/// @param text The text.
/// @return The kept characters, with runs of blanks as one space.
std::string kept_characters(std::string_view text)
{
    std::string kept;
    for (const char character : text) {
        const auto each = static_cast<unsigned char>(character);
        if (ends_name(each)) { break; }
        if (each == ' ') {
            if (!kept.empty() && kept.back() != ' ') { kept.push_back(' '); }
        } else if (is_kept(each)) {
            kept.push_back(character);
        }
    }
    return kept;
}

/// @brief Takes out every run of digits long enough to be a serial number.
/// @param text The text.
/// @return The text without those runs.
std::string without_digit_runs(const std::string& text)
{
    std::string kept;
    for (std::size_t at = 0; at < text.size();) {
        if (!is_digit(text[at])) {
            kept.push_back(text[at++]);
            continue;
        }
        std::size_t end = at;
        while (end < text.size() && is_digit(text[end])) { ++end; }
        if (end - at < DeviceText::shortest_digit_run_removed) { kept.append(text, at, end - at); }
        at = end;
    }
    return kept;
}

/// @brief Collapses the blanks a removal left, cuts the text to its length and trims it.
/// @param text The text.
/// @return The tidy text, empty when nothing is left.
std::string tidied(const std::string& text)
{
    std::string tidy;
    for (const char character : text) {
        if (tidy.size() == DeviceText::max_length) { break; }
        if (character == ' ' && (tidy.empty() || tidy.back() == ' ')) { continue; }
        tidy.push_back(character);
    }
    if (!tidy.empty() && tidy.back() == ' ') { tidy.pop_back(); }
    return tidy;
}

} // namespace

DeviceText::DeviceText(std::string_view text) : text_(tidied(without_digit_runs(kept_characters(text.substr(0, max_scanned)))))
{
    if (text_.empty()) { text_ = "unknown"; }
}

} // namespace qvn::application
