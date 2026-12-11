#include "qvntuner/teletext.hpp"

namespace qvntuner {

namespace {

/// @brief The most a magazine number holds, and the least.
constexpr std::uint8_t first_magazine = 1;
constexpr std::uint8_t last_magazine = 8;

/// @brief Reads one hexadecimal digit of either case.
/// @return The value from 0 to 15, or nothing for another character.
std::optional<std::uint8_t> hexadecimal_digit(char character) noexcept
{
    if (character >= '0' && character <= '9') { return static_cast<std::uint8_t>(character - '0'); }
    if (character >= 'a' && character <= 'f') { return static_cast<std::uint8_t>(character - 'a' + 10); }
    if (character >= 'A' && character <= 'F') { return static_cast<std::uint8_t>(character - 'A' + 10); }
    return std::nullopt;
}

/// @brief Writes one value from 0 to 15 as a lowercase hexadecimal digit.
char digit_of(std::uint8_t value) noexcept
{
    return static_cast<char>(value < 10 ? '0' + value : 'a' + (value - 10));
}

} // namespace

std::optional<TeletextAddress> TeletextAddress::from_parts(std::uint8_t magazine, std::uint8_t page) noexcept
{
    if (magazine < first_magazine || magazine > last_magazine) { return std::nullopt; }
    return TeletextAddress(magazine, page);
}

std::optional<TeletextAddress> TeletextAddress::from_label(std::string_view label) noexcept
{
    if (label.size() != 3 || label[0] < '1' || label[0] > '8') { return std::nullopt; }
    const auto high = hexadecimal_digit(label[1]);
    const auto low = hexadecimal_digit(label[2]);
    if (!high || !low) { return std::nullopt; }
    return TeletextAddress(static_cast<std::uint8_t>(label[0] - '0'), static_cast<std::uint8_t>((*high << 4) | *low));
}

std::uint8_t TeletextAddress::magazine() const noexcept
{
    return magazine_;
}

std::uint8_t TeletextAddress::page() const noexcept
{
    return page_;
}

std::array<char, 3> TeletextAddress::label() const noexcept
{
    return {digit_of(magazine_), digit_of(static_cast<std::uint8_t>(page_ >> 4)), digit_of(static_cast<std::uint8_t>(page_ & 0x0F))};
}

} // namespace qvntuner
