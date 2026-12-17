#include "application/component_pick.hpp"
#include "domain/letter_code.hpp"

#include <charconv>
#include <format>
#include <limits>
#include <utility>

namespace qvn::application {

namespace {

/// @brief The lowest identifier a pick may name: the ones below it carry system tables.
constexpr std::uint32_t lowest_pid = 0x0010;
/// @brief The highest identifier a pick may name: the two above it are reserved.
constexpr std::uint32_t highest_pid = 0x1FFE;

/// @brief Tells whether a class of component declares a language.
/// @param kind The class.
/// @return True for audio, subtitle and teletext.
bool declares_language(ComponentClass kind) noexcept
{
    switch (kind) {
    case ComponentClass::audio:
    case ComponentClass::subtitle:
    case ComponentClass::teletext: return true;
    case ComponentClass::video:
    case ComponentClass::data: return false;
    }
    std::unreachable();
}

/// @brief Tells whether a text is a language code a pick may name.
/// @param text The text.
/// @return True for three lowercase letters.
bool is_language(std::string_view text) noexcept
{
    return !text.empty() && domain::LanguageCode::from(text).has_value();
}

/// @brief Finds a class by its name in the text form.
/// @param name The name.
/// @return The class, or nothing for a name this version does not know.
std::optional<ComponentClass> class_named(std::string_view name) noexcept
{
    for (std::size_t index = 0; index < component_class_count; ++index) {
        const auto kind = static_cast<ComponentClass>(index);
        if (code_of(kind) == name) { return kind; }
    }
    return std::nullopt;
}

/// @brief Reads an identifier written in decimal or as `0x` and hexadecimal digits.
/// @param text The text.
/// @return The number, or nothing for any other text.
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

/// @brief Reads one `class[:language][@pid]` entry of the text form.
/// @param entry The entry.
/// @return The pick, or nothing for an entry outside the form.
std::optional<ComponentPick> pick_from(std::string_view entry)
{
    ComponentPick pick;
    if (const auto at = entry.find('@'); at != std::string_view::npos) {
        const auto pid = pid_from(entry.substr(at + 1));
        if (!pid || *pid > (std::numeric_limits<std::uint16_t>::max)()) { return std::nullopt; }
        pick.pid = static_cast<std::uint16_t>(*pid);
        entry = entry.substr(0, at);
    }
    if (const auto colon = entry.find(':'); colon != std::string_view::npos) {
        pick.language = std::string(entry.substr(colon + 1));
        entry = entry.substr(0, colon);
    }
    const auto kind = class_named(entry);
    if (!kind) { return std::nullopt; }
    pick.kind = *kind;
    return pick;
}

} // namespace

std::optional<ComponentPicks> ComponentPicks::make(std::vector<ComponentPick> picks)
{
    if (picks.empty() || picks.size() > most) { return std::nullopt; }
    for (std::size_t index = 0; index < picks.size(); ++index) {
        const auto& pick = picks[index];
        if (static_cast<std::size_t>(pick.kind) >= component_class_count) { return std::nullopt; }
        if (pick.language && (!declares_language(pick.kind) || !is_language(*pick.language))) { return std::nullopt; }
        if (pick.pid && (*pick.pid < lowest_pid || *pick.pid > highest_pid)) { return std::nullopt; }
        const auto earlier = picks.begin() + static_cast<std::ptrdiff_t>(index);
        if (std::ranges::find(picks.begin(), earlier, pick) != earlier) { return std::nullopt; }
    }
    return ComponentPicks(std::move(picks));
}

std::optional<ComponentPicks> ComponentPicks::parse(std::string_view text)
{
    std::vector<ComponentPick> picks;
    while (true) {
        const auto comma = text.find(',');
        auto pick = pick_from(text.substr(0, comma));
        if (!pick) { return std::nullopt; }
        picks.push_back(std::move(*pick));
        if (comma == std::string_view::npos) { break; }
        text.remove_prefix(comma + 1);
        if (picks.size() == most) { return std::nullopt; }
    }
    return make(std::move(picks));
}

bool ComponentPicks::matches(const ComponentFacts& component) const noexcept
{
    if (picks_.empty()) { return true; }
    return std::ranges::any_of(picks_, [&](const ComponentPick& pick) {
        return pick.kind == component.kind && (!pick.language || *pick.language == component.language) && (!pick.pid || *pick.pid == component.pid);
    });
}

std::string ComponentPicks::text() const
{
    std::string written;
    for (const auto& pick : picks_) {
        if (!written.empty()) { written += ','; }
        written += code_of(pick.kind);
        if (pick.language) { written += ':' + *pick.language; }
        if (pick.pid) { written += std::format("@0x{:04x}", *pick.pid); }
    }
    return written;
}

} // namespace qvn::application