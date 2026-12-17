#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace qvn::application {

/// @brief Names the class of a component of a programme, as the stream type and the descriptors of the programme map classify it.
enum class ComponentClass {
    /// @brief A video stream.
    video,
    /// @brief An audio stream.
    audio,
    /// @brief A subtitle stream that DVB subtitling codes.
    subtitle,
    /// @brief A teletext stream.
    teletext,
    /// @brief Any other stream of the programme map.
    data,
};

/// @brief The names of the classes in the text form of a selection, in the order of the enumeration, which ends with `data`.
inline constexpr std::array<std::string_view, 5> component_class_names{"video", "audio", "subtitle", "teletext", "data"};

static_assert(static_cast<std::size_t>(ComponentClass::data) + 1 == component_class_names.size(), "A class was added: name it, and keep `data` last.");

/// @brief The number of classes this version names.
inline constexpr std::size_t component_class_count = component_class_names.size();

/// @brief Gets the name of a class in the text form of a selection.
/// @param kind The class.
/// @return The name, with static storage; `unknown` for a value this version does not name.
[[nodiscard]] constexpr std::string_view code_of(ComponentClass kind) noexcept
{
    const auto index = static_cast<std::size_t>(kind);
    return index < component_class_names.size() ? component_class_names[index] : std::string_view("unknown");
}

/// @brief Picks components by class and, when given, language and packet identifier.
struct ComponentPick {
    /// @brief The class to pick.
    ComponentClass kind = ComponentClass::video;
    /// @brief The language as three lowercase letters, or nothing for any.
    std::optional<std::string> language{};
    /// @brief The packet identifier, or nothing for any.
    std::optional<std::uint16_t> pid{};

    /// @brief Compares two picks.
    /// @return True when class, language and identifier are the same.
    [[nodiscard]] friend bool operator==(const ComponentPick&, const ComponentPick&) = default;
};

/// @brief What a pick looks at in a component: its class, its language and its packet identifier.
struct ComponentFacts {
    /// @brief The class.
    ComponentClass kind = ComponentClass::data;
    /// @brief The language, or empty when the component declares none; it is read, never kept.
    std::string_view language{};
    /// @brief The packet identifier.
    std::uint16_t pid = 0;
};

/// @brief One component the programme map of a service names.
struct ListedComponent {
    /// @brief The packet identifier.
    std::uint16_t pid = 0;
    /// @brief The stream type of the map.
    std::uint8_t stream_type = 0;
    /// @brief The class.
    ComponentClass kind = ComponentClass::data;
    /// @brief The language the descriptors declare, or empty.
    std::string language;
    /// @brief The descriptors of the entry, as the map carries them.
    std::vector<std::uint8_t> descriptors;

    /// @brief Gets what a pick looks at.
    /// @return The facts, which borrow the language of this component.
    [[nodiscard]] ComponentFacts facts() const noexcept { return ComponentFacts{kind, language, pid}; }
};

/// @brief Tells which components of a service a stream carries: all of them, or the ones some picks match.
/// @details A value that is always valid: one to sixteen picks, none repeated, each language three lowercase letters on a class that
/// declares one, each identifier from 0x0010 to 0x1FFE. The default value is all components. The text form is a comma separated list of
/// `class[:language][@pid]` with the identifier in decimal or `0x` and hexadecimal digits; the canonical text writes it as four lowercase
/// hexadecimal digits.
class ComponentPicks {
public:
    /// @brief The most picks a list may hold.
    static constexpr std::size_t most = 16;

    /// @brief Makes the list that picks every component.
    ComponentPicks() noexcept = default;

    /// @brief Makes a list of picks.
    /// @param picks One to `most` picks.
    /// @return The list, or nothing for an empty or too long list, a repeated pick, a class this version does not name, a language that is not
    /// three lowercase letters or that goes with a class that has none, or an identifier outside 0x0010 to 0x1FFE.
    [[nodiscard]] static std::optional<ComponentPicks> make(std::vector<ComponentPick> picks);

    /// @brief Reads a list from its text.
    /// @param text The text form.
    /// @return The list, or nothing for a text outside the form, an empty one included, or a list `make` would refuse.
    [[nodiscard]] static std::optional<ComponentPicks> parse(std::string_view text);

    /// @brief Tells whether the list picks every component.
    /// @return True for the default list.
    [[nodiscard]] bool all() const noexcept { return picks_.empty(); }

    /// @brief Gets the picks.
    /// @return The picks in the order given; none for the list that picks every component.
    [[nodiscard]] const std::vector<ComponentPick>& picks() const noexcept { return picks_; }

    /// @brief Tells whether a component is picked.
    /// @param component The component.
    /// @return True when the list picks every component or one pick matches by class, language and identifier.
    [[nodiscard]] bool matches(const ComponentFacts& component) const noexcept;

    /// @brief Tells whether a listed component is picked.
    /// @param component The component.
    /// @return What `matches` says of its facts.
    [[nodiscard]] bool matches(const ListedComponent& component) const noexcept { return matches(component.facts()); }

    /// @brief Gets the canonical text, which `parse` reads back; empty for the list that picks every component.
    /// @return The text.
    [[nodiscard]] std::string text() const;

    /// @brief Compares two lists.
    /// @return True when both hold the same picks in the same order.
    [[nodiscard]] friend bool operator==(const ComponentPicks&, const ComponentPicks&) = default;

private:
    /// @brief Holds picks already checked.
    /// @param picks The picks.
    explicit ComponentPicks(std::vector<ComponentPick> picks) noexcept : picks_(std::move(picks)) {}

    std::vector<ComponentPick> picks_;
};

} // namespace qvn::application