#pragma once

#include <expected>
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

/// @brief Gets the value of an expected that a case relies on, and fails the case when it holds an error.
/// @tparam T The type of the value.
/// @tparam E The type of the error.
/// @param value The expected.
/// @return The value.
/// @exception std::logic_error The expected holds an error; the case reports it as a failure.
template <typename T, typename E>
[[nodiscard]] const T& present(const std::expected<T, E>& value)
{
    if (!value.has_value()) { throw std::logic_error("the expected the case relies on holds an error"); }
    return *value;
}

} // namespace qvn::testing