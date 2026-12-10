#pragma once

#include <expected>
#include <optional>
#include <string>
#include <string_view>

namespace qvn::delivery {

/// @brief Names why the body of a request to scan was refused.
enum class ScanRequestError {
    /// @brief The body is not an empty object or `{"plan":"<name>"}`.
    malformed,
};

/// @brief Gets the stable code of a refused request to scan.
/// @param error The refusal.
/// @return The code.
[[nodiscard]] constexpr std::string_view code_of(ScanRequestError error) noexcept
{
    switch (error) {
    case ScanRequestError::malformed: return "scan.invalid";
    }
    return "scan.unknown";
}

/// @brief Reads the body of `POST /api/v1/scan`.
class ScanRequestDocuments final {
public:
    /// @brief Reads the plan a request names.
    /// @param body The request body: empty or blank, `{}`, or an object whose only member is `plan`, a string.
    /// @return The name of the plan, nothing when the request asks for the configured plan, or the refusal. A member
    /// repeated, a member of another name, a plan that is not a string and text after the document are refused.
    [[nodiscard]] std::expected<std::optional<std::string>, ScanRequestError> plan(std::string_view body) const;
};

} // namespace qvn::delivery
