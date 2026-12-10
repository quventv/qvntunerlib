#pragma once

#include <optional>
#include <stdexcept>

namespace qvn::testing {

/// @brief Gets the value of an optional that a case relies on, and fails the case when there is none.
/// @tparam T The type of the value.
/// @param value The optional.
/// @return The value.
/// @exception std::logic_error The optional is empty; the case reports it as a failure.
template <typename T>
[[nodiscard]] const T& present(const std::optional<T>& value)
{
    if (!value.has_value()) { throw std::logic_error("the optional the case relies on is empty"); }
    return *value;
}

/// @brief Gets the value of an optional that a case relies on and changes, and fails the case when there is none.
/// @tparam T The type of the value.
/// @param value The optional.
/// @return The value.
/// @exception std::logic_error The optional is empty; the case reports it as a failure.
template <typename T>
[[nodiscard]] T& present(std::optional<T>& value)
{
    if (!value.has_value()) { throw std::logic_error("the optional the case relies on is empty"); }
    return *value;
}

} // namespace qvn::testing