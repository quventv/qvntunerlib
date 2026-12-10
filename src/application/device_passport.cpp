#include "application/device_passport.hpp"

#include <string_view>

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

} // namespace

DeviceText::DeviceText(std::string_view text)
{
    for (const char character : text) {
        const auto each = static_cast<unsigned char>(character);
        if (name_.size() == max_length || ends_name(each)) { break; }
        if (each == ' ') {
            if (!name_.empty() && name_.back() != ' ') { name_.push_back(' '); }
        } else if (is_kept(each)) {
            name_.push_back(character);
        }
    }
    if (!name_.empty() && name_.back() == ' ') { name_.pop_back(); }
    if (name_.empty()) { name_ = "unknown"; }
}

} // namespace qvn::application
