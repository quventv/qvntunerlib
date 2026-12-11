#include "qvntuner/selection.hpp"

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace qvntuner {

namespace {

constexpr std::uint32_t lowest_pid = 0x0010;
constexpr std::uint32_t highest_pid = 0x1FFE;

/// @brief Tells whether a kind of component declares a language.
bool declares_language(ComponentKind kind) noexcept
{
    switch (kind) {
    case ComponentKind::audio:
    case ComponentKind::subtitle:
    case ComponentKind::teletext: return true;
    case ComponentKind::video:
    case ComponentKind::data: return false;
    }
    std::unreachable();
}

bool is_language(std::string_view text) noexcept
{
    return text.size() == 3 && std::ranges::all_of(text, [](char letter) { return letter >= 'a' && letter <= 'z'; });
}

std::optional<ComponentKind> kind_named(std::string_view name) noexcept
{
    for (std::size_t index = 0; index < component_kind_count; ++index) {
        const auto kind = static_cast<ComponentKind>(index);
        if (code_of(kind) == name) { return kind; }
    }
    return std::nullopt;
}

/// @brief Reads an identifier written in decimal or as `0x` and hexadecimal digits, with nothing else around it.
std::optional<std::uint32_t> pid_from(std::string_view text) noexcept
{
    int base = 10;
    if (text.starts_with("0x")) {
        base = 16;
        text.remove_prefix(2);
    }
    if (text.empty()) { return std::nullopt; }
    std::uint32_t value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value, base);
    if (error != std::errc{} || end != text.data() + text.size()) { return std::nullopt; }
    return value;
}

std::expected<ComponentSelector, Error> selector_from(std::string_view entry)
{
    const auto refused = std::unexpected(Error::invalid_component_selection);
    ComponentSelector selector;
    const auto at = entry.find('@');
    if (at != std::string_view::npos) {
        const auto pid = pid_from(entry.substr(at + 1));
        if (!pid || *pid > 0xFFFF) { return refused; }
        selector.pid = static_cast<std::uint16_t>(*pid);
        entry = entry.substr(0, at);
    }
    const auto colon = entry.find(':');
    if (colon != std::string_view::npos) {
        selector.language = std::string(entry.substr(colon + 1));
        entry = entry.substr(0, colon);
    }
    const auto kind = kind_named(entry);
    if (!kind) { return refused; }
    selector.kind = *kind;
    return selector;
}

} // namespace

std::expected<ComponentSelection, Error> ComponentSelection::make(std::vector<ComponentSelector> selectors)
{
    if (selectors.empty() || selectors.size() > most) { return std::unexpected(Error::invalid_component_selection); }
    for (std::size_t index = 0; index < selectors.size(); ++index) {
        const auto& selector = selectors[index];
        if (selector.language && (!declares_language(selector.kind) || !is_language(*selector.language))) {
            return std::unexpected(Error::invalid_component_selection);
        }
        if (selector.pid && (*selector.pid < lowest_pid || *selector.pid > highest_pid)) { return std::unexpected(Error::invalid_component_selection); }
        if (std::ranges::find(selectors.begin(), selectors.begin() + static_cast<std::ptrdiff_t>(index), selector) != selectors.begin() + static_cast<std::ptrdiff_t>(index)) {
            return std::unexpected(Error::invalid_component_selection);
        }
    }
    return ComponentSelection(std::move(selectors));
}

std::expected<ComponentSelection, Error> ComponentSelection::parse(std::string_view text)
{
    std::vector<ComponentSelector> selectors;
    while (true) {
        const auto comma = text.find(',');
        auto selector = selector_from(text.substr(0, comma));
        if (!selector) { return std::unexpected(selector.error()); }
        selectors.push_back(std::move(*selector));
        if (comma == std::string_view::npos) { break; }
        text.remove_prefix(comma + 1);
        if (selectors.size() == most) { return std::unexpected(Error::invalid_component_selection); }
    }
    return make(std::move(selectors));
}

std::string ComponentSelection::text() const
{
    std::string written;
    for (const auto& selector : selectors_) {
        if (!written.empty()) { written += ','; }
        written += code_of(selector.kind);
        if (selector.language) { written += ':' + *selector.language; }
        if (selector.pid) { written += std::format("@0x{:04x}", *selector.pid); }
    }
    return written;
}

} // namespace qvntuner