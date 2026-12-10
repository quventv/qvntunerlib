#include "adapters/linuxdvb/frontend_node.hpp"

#include <cstdint>

#include "application/decimal_text.hpp"

namespace qvn::adapters::linuxdvb {

namespace {

/// @brief Takes a prefix off a text.
/// @param text The text, shortened on success.
/// @param prefix The prefix.
/// @return `true` if the text began with the prefix; otherwise, `false`, leaving the text as it was.
bool strip(std::string_view& text, std::string_view prefix) noexcept
{
    if (!text.starts_with(prefix)) { return false; }
    text.remove_prefix(prefix.size());
    return true;
}

/// @brief Takes the leading digits off a text and reads them.
/// @param text The text, shortened on success.
/// @return The number, or nothing when the text has no digit or more than `FrontendNode::max_digits`.
std::optional<std::size_t> number(std::string_view& text) noexcept
{
    std::size_t digits = 0;
    while (digits < text.size() && text[digits] >= '0' && text[digits] <= '9') { ++digits; }
    if (digits == 0 || digits > FrontendNode::max_digits) { return std::nullopt; }
    const auto value = application::DecimalText(text.substr(0, digits)).as<std::uint16_t>();
    if (!value) { return std::nullopt; }
    text.remove_prefix(digits);
    return *value;
}

} // namespace

std::optional<FrontendNode> FrontendNode::parse(std::string_view name)
{
    if (!strip(name, "/dev/dvb/adapter")) { return std::nullopt; }
    const auto adapter = number(name);
    if (!adapter || !strip(name, "/frontend")) { return std::nullopt; }
    const auto frontend = number(name);
    if (!frontend || !name.empty()) { return std::nullopt; }
    return FrontendNode{*adapter, *frontend};
}

} // namespace qvn::adapters::linuxdvb
