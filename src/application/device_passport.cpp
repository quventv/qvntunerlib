#include "application/device_passport.hpp"

#include <string>
#include <string_view>
#include <utility>

namespace qvn::application {

namespace {

bool ends_name(unsigned char each) noexcept
{
    constexpr std::string_view enders = "\\/#{}:";
    return enders.find(static_cast<char>(each)) != std::string_view::npos;
}

bool is_kept(unsigned char each) noexcept
{
    constexpr std::string_view punctuation = ".-_+()";
    return (each >= 'a' && each <= 'z') || (each >= 'A' && each <= 'Z') || (each >= '0' && each <= '9') ||
           punctuation.find(static_cast<char>(each)) != std::string_view::npos;
}

bool is_digit(char each) noexcept
{
    return each >= '0' && each <= '9';
}

} // namespace

DeviceText::DeviceText(std::string_view text)
{
    std::string kept;
    for (const char character : text.substr(0, max_scanned)) {
        const auto each = static_cast<unsigned char>(character);
        if (ends_name(each)) { break; }
        if (each == ' ') {
            if (!kept.empty() && kept.back() != ' ') { kept.push_back(' '); }
        } else if (is_kept(each)) {
            kept.push_back(character);
        }
    }
    // A long digit run may be a serial number; drop it whole.
    for (std::size_t at = 0; at < kept.size();) {
        if (!is_digit(kept[at])) {
            text_.push_back(kept[at++]);
            continue;
        }
        std::size_t end = at;
        while (end < kept.size() && is_digit(kept[end])) { ++end; }
        if (end - at < longest_digit_run + 1) { text_.append(kept, at, end - at); }
        at = end;
    }
    std::string tidy;
    for (const char character : text_) {
        if (tidy.size() == max_length) { break; }
        if (character == ' ' && (tidy.empty() || tidy.back() == ' ')) { continue; }
        tidy.push_back(character);
    }
    if (!tidy.empty() && tidy.back() == ' ') { tidy.pop_back(); }
    text_ = tidy.empty() ? "unknown" : std::move(tidy);
}
} // namespace qvn::application
