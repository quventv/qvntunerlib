#include "qvntuner/teletext.hpp"

#include "application/hex_text.hpp"
#include "application/teletext/page_cache.hpp"

namespace qvntuner {

namespace {

using PageKey = qvn::application::teletext::TeletextPageKey;

/// @brief Writes one value from 0 to 15 as a lowercase hexadecimal digit.
/// @param value The value.
/// @return The digit.
char digit_of(std::uint8_t value) noexcept
{
    return static_cast<char>(value < 10 ? '0' + value : 'a' + (value - 10));
}

} // namespace

std::optional<TeletextAddress> TeletextAddress::from_parts(std::uint8_t magazine, std::uint8_t page) noexcept
{
    if (magazine < PageKey::first_magazine || magazine > PageKey::last_magazine) { return std::nullopt; }
    return TeletextAddress(magazine, page);
}

std::optional<TeletextAddress> TeletextAddress::from_label(std::string_view label) noexcept
{
    if (label.size() != 3 || label[0] < '0' || label[0] > '9') { return std::nullopt; }
    const auto page = qvn::application::HexText(label.substr(1)).as<std::uint8_t>();
    if (!page) { return std::nullopt; }
    return from_parts(static_cast<std::uint8_t>(label[0] - '0'), *page);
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
