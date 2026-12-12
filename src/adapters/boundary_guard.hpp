#pragma once

#include <concepts>
#include <exception>
#include <functional>
#include <stdexcept>
#include <string_view>

namespace qvn::adapters {

/// @brief The statuses a C boundary answers when an exception reaches it.
/// @tparam Status What the export answers.
template <typename Status>
struct BoundaryStatuses {
    /// @brief The answer to an `std::invalid_argument`.
    Status invalid;
    /// @brief The answer to every other exception.
    Status failed;
};

/// @brief Runs an operation so that no exception crosses a C boundary.
/// @tparam Status What the export answers.
/// @param statuses The answers for an exception.
/// @param operation The work of the export.
/// @param refuse Records the text of an exception and gives the answer; it must not throw.
/// @return The answer of the operation, or of `refuse`.
template <typename Status, std::invocable Operation, std::invocable<Status, std::string_view> Refuse>
[[nodiscard]] Status guarded(const BoundaryStatuses<Status>& statuses, Operation&& operation, Refuse&& refuse) noexcept
{
    try { return std::invoke(operation); }
    catch (const std::invalid_argument& error) { return std::invoke(refuse, statuses.invalid, std::string_view(error.what())); }
    catch (const std::exception& error) { return std::invoke(refuse, statuses.failed, std::string_view(error.what())); }
    catch (...) { return std::invoke(refuse, statuses.failed, std::string_view("bridge.unknown_failure")); }
}

} // namespace qvn::adapters
