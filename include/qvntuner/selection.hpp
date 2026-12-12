#pragma once

/// @file
/// @brief Defines which components of a service a stream carries, and what a stream is opened with.

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "qvntuner/error.hpp"
#include "qvntuner/export.hpp"

namespace qvntuner {

/// @brief Names the kind of a component of a service, as the tables of the broadcast classify it.
enum class ComponentKind {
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

/// @brief Gets the code of a kind in the documents of the HTTP interface and in the text of a selection.
/// @param kind The kind.
/// @return The code, with static storage; `unknown` for a value this version does not name.
[[nodiscard]] constexpr std::string_view code_of(ComponentKind kind) noexcept
{
    switch (kind) {
    case ComponentKind::video: return "video";
    case ComponentKind::audio: return "audio";
    case ComponentKind::subtitle: return "subtitle";
    case ComponentKind::teletext: return "teletext";
    case ComponentKind::data: return "data";
    }
    return "unknown";
}

/// @brief The number of kinds of component this version names, derived from `code_of` so that a kind added to the enumeration is counted.
inline constexpr std::size_t component_kind_count = [] {
    std::size_t count = 0;
    while (code_of(static_cast<ComponentKind>(count)) != "unknown") { ++count; }
    return count;
}();

/// @brief Picks components of a service by their kind and, when given, their language and their packet identifier.
/// @details A component matches when its kind is `kind`, its language is `language` if one is given, and its packet identifier is
/// `pid` if one is given. The language is compared with the code the stream declares, so a stream that declares `deu` is not found
/// by `ger`.
struct ComponentSelector {
    /// @brief The kind of component to pick.
    ComponentKind kind = ComponentKind::video;
    /// @brief The language as three lowercase letters of ISO 639-2, or nothing for any. Only audio, subtitle and teletext
    /// components declare one, so a language with another kind is refused.
    std::optional<std::string> language{};
    /// @brief The packet identifier, from 0x0010 to 0x1FFE, or nothing for any.
    std::optional<std::uint16_t> pid{};

    /// @brief Compares two selectors.
    /// @return True when kind, language and identifier are the same.
    [[nodiscard]] friend bool operator==(const ComponentSelector&, const ComponentSelector&) = default;
};

/// @brief Tells which components of a service a stream carries: all of them, or the ones some selectors pick.
/// @details A selection is a value that is always valid, so a function that takes one cannot be handed a list it would refuse. The
/// default selection is all components, which is what a stream carries when no selection is asked for. A selector that matches no
/// component is not an error: the stream carries what the others pick, and nothing else but what a single-program stream always
/// holds (see `ChannelStream::components`).
///
/// The text form is a comma separated list of `kind[:language][@pid]`, for instance `video,audio:ita,subtitle:eng@0x0301,teletext`;
/// the identifier is decimal or `0x` followed by hexadecimal digits, and no part has a space.
class QVNTUNER_API ComponentSelection {
public:
    /// @brief The most selectors a selection may hold.
    static constexpr std::size_t most = 16;

    /// @brief Makes the selection of all components.
    ComponentSelection() noexcept = default;

    /// @brief Makes the selection of all components.
    /// @return The selection.
    [[nodiscard]] static ComponentSelection all() noexcept { return {}; }

    /// @brief Makes a selection of the components the selectors pick.
    /// @param selectors At least one selector and at most `most`, none the same as another.
    /// @return The selection, or `Error::invalid_component_selection` for an empty list, one longer than `most`, a repeated
    /// selector, a kind this version does not name, a language that is not three lowercase letters or that goes with a kind that
    /// has none, or a packet identifier outside 0x0010 to 0x1FFE.
    [[nodiscard]] static std::expected<ComponentSelection, Error> make(std::vector<ComponentSelector> selectors);

    /// @brief Reads a selection from its text.
    /// @param text The text, in the form the class describes.
    /// @return The selection, or `Error::invalid_component_selection` for a text outside the form, an empty one included, or a list
    /// `make` would refuse.
    [[nodiscard]] static std::expected<ComponentSelection, Error> parse(std::string_view text);

    /// @brief Tells whether the selection is all components.
    /// @return True for the default selection.
    [[nodiscard]] bool is_all() const noexcept { return selectors_.empty(); }

    /// @brief Gets the selectors.
    /// @return The selectors, in the order given; none for the selection of all components.
    [[nodiscard]] const std::vector<ComponentSelector>& selectors() const noexcept { return selectors_; }

    /// @brief Gets the selection in its canonical text, the one `parse` accepts back; empty for the selection of all components.
    /// @return The text.
    [[nodiscard]] std::string text() const;

    /// @brief Compares two selections.
    /// @return True when both pick with the same selectors in the same order.
    [[nodiscard]] friend bool operator==(const ComponentSelection&, const ComponentSelection&) = default;

private:
    explicit ComponentSelection(std::vector<ComponentSelector> selectors) noexcept : selectors_(std::move(selectors)) {}

    std::vector<ComponentSelector> selectors_;
};

/// @brief Holds what a stream of a channel or of a recording is opened with.
struct OpenOptions {
    /// @brief The components the stream carries; all of them by default.
    ComponentSelection selection{};
};

} // namespace qvntuner
