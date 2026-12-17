#pragma once

namespace qvn::testing {

/// @brief Takes the result of a call a case makes for its effect alone, which a checked return type would otherwise report as lost.
/// @tparam T The type of the result.
/// @param result The result.
template <typename T>
constexpr void discard(const T& /*result*/) noexcept
{
}

} // namespace qvn::testing