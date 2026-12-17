#include "qvntuner/selection.hpp"

#include <algorithm>
#include <utility>

#include "application/component_pick.hpp"
#include "domain/contract.hpp"

namespace qvntuner {

namespace {

static_assert(ComponentSelection::most == qvn::application::ComponentPicks::most, "The two limits of selectors are one.");

using qvn::application::ComponentClass;
using qvn::application::ComponentPick;
using qvn::application::ComponentPicks;

/// @brief Gets the class of the application for a kind of the public interface.
/// @param kind The kind.
/// @return The class.
ComponentClass class_of(ComponentKind kind) noexcept
{
    switch (kind) {
    case ComponentKind::video: return ComponentClass::video;
    case ComponentKind::audio: return ComponentClass::audio;
    case ComponentKind::subtitle: return ComponentClass::subtitle;
    case ComponentKind::teletext: return ComponentClass::teletext;
    case ComponentKind::data: return ComponentClass::data;
    }
    std::unreachable();
}

/// @brief Gets the kind of the public interface for a class of the application.
/// @param kind The class.
/// @return The kind.
ComponentKind kind_of(ComponentClass kind) noexcept
{
    switch (kind) {
    case ComponentClass::video: return ComponentKind::video;
    case ComponentClass::audio: return ComponentKind::audio;
    case ComponentClass::subtitle: return ComponentKind::subtitle;
    case ComponentClass::teletext: return ComponentKind::teletext;
    case ComponentClass::data: return ComponentKind::data;
    }
    std::unreachable();
}

/// @brief Turns selectors into picks.
/// @param selectors The selectors.
/// @return The picks.
std::vector<ComponentPick> picks_of(const std::vector<ComponentSelector>& selectors)
{
    std::vector<ComponentPick> picks;
    picks.reserve(selectors.size());
    for (const auto& selector : selectors) { picks.push_back(ComponentPick{class_of(selector.kind), selector.language, selector.pid}); }
    return picks;
}

/// @brief Turns picks into selectors.
/// @param picks The picks.
/// @return The selectors.
std::vector<ComponentSelector> selectors_of(const std::vector<ComponentPick>& picks)
{
    std::vector<ComponentSelector> selectors;
    selectors.reserve(picks.size());
    for (const auto& pick : picks) { selectors.push_back(ComponentSelector{kind_of(pick.kind), pick.language, pick.pid}); }
    return selectors;
}

} // namespace

std::expected<ComponentSelection, Error> ComponentSelection::make(std::vector<ComponentSelector> selectors)
{
    const auto named = std::ranges::all_of(selectors, [](const ComponentSelector& each) { return static_cast<std::size_t>(each.kind) < component_kind_count; });
    if (!named || !ComponentPicks::make(picks_of(selectors))) { return std::unexpected(Error::invalid_component_selection); }
    return ComponentSelection(std::move(selectors));
}

std::expected<ComponentSelection, Error> ComponentSelection::parse(std::string_view text)
{
    const auto picks = ComponentPicks::parse(text);
    if (!picks) { return std::unexpected(Error::invalid_component_selection); }
    return ComponentSelection(selectors_of(picks->picks()));
}

std::string ComponentSelection::text() const
{
    if (is_all()) { return {}; }
    const auto picks = ComponentPicks::make(picks_of(selectors_));
    QVN_EXPECTS(picks.has_value());
    return picks->text();
}

} // namespace qvntuner