#pragma once

#include <cstddef>
#include <string_view>

namespace qvn::application {

/// @brief Names why a channel grid, a band plan or a plan table was refused.
enum class BandPlanError {
    /// @brief A line or a field does not follow the table syntax.
    syntax,
    /// @brief A number lies outside what a grid can carry.
    range,
    /// @brief A plan names a kind no leaf is registered for.
    unknown_kind,
    /// @brief Two plans of one table share a name.
    duplicate_name,
    /// @brief No plan has the requested name.
    unknown_plan,
    /// @brief The table holds no plan.
    empty,
    /// @brief The table is larger than the limits allow.
    too_large,
};

/// @brief Gets the stable code of a band plan error.
/// @param error The error.
/// @return The diagnostic code.
[[nodiscard]] constexpr std::string_view code_of(BandPlanError error) noexcept
{
    switch (error) {
    case BandPlanError::syntax: return "band_plan.syntax";
    case BandPlanError::range: return "band_plan.range";
    case BandPlanError::unknown_kind: return "band_plan.unknown_kind";
    case BandPlanError::duplicate_name: return "band_plan.duplicate_name";
    case BandPlanError::unknown_plan: return "band_plan.unknown_plan";
    case BandPlanError::empty: return "band_plan.empty";
    case BandPlanError::too_large: return "band_plan.too_large";
    }
    return "band_plan.unknown";
}

/// @brief Carries a refusal and the table line that caused it.
struct BandPlanFailure {
    /// @brief The reason.
    BandPlanError error;
    /// @brief The one-based line of the table, or zero when no line is to blame.
    std::size_t line{};
};

} // namespace qvn::application
