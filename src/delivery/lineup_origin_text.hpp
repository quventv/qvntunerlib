#pragma once

#include <optional>
#include <string_view>

#include "application/lineup_source.hpp"

namespace qvn::delivery {

/// @brief Writes the origin from the line-up role in the native interface.
/// @param origin The origin reported by the application.
/// @return The wire name, or nothing for a value outside the enumeration.
[[nodiscard]] constexpr std::optional<std::string_view> code_of(application::LineupOrigin origin) noexcept
{
    switch (origin) {
    case application::LineupOrigin::empty: return "empty";
    case application::LineupOrigin::restored: return "restored";
    case application::LineupOrigin::scanned: return "scanned";
    }
    return std::nullopt;
}

} // namespace qvn::delivery
