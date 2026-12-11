#pragma once

#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace qvn::delivery {

/// @brief Names why the body of a request to scan was refused.
enum class ScanRequestError {
    /// @brief The body is not an empty object, `{"plan":"<name>"}` or `{"carriers":["<carrier>",...]}`.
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

/// @brief The body asks for the plan the device is configured with.
struct ConfiguredScanBody {};

/// @brief The body names a plan of the plan table.
struct NamedScanBody {
    /// @brief The name, as the body wrote it.
    std::string plan;
};

/// @brief The body lists carriers, as the body wrote them; the grammar is checked by whoever starts the scan.
struct CarrierScanBody {
    /// @brief The texts, in order.
    std::vector<std::string> carriers;
};

/// @brief What the body of a request to scan asks for.
using ScanBody = std::variant<ConfiguredScanBody, NamedScanBody, CarrierScanBody>;

/// @brief Reads the body of `POST /api/v1/scan`.
class ScanRequestDocuments final {
public:
    /// @brief Reads what a request asks the scan to visit.
    /// @param body The request body: empty or blank, `{}`, or an object whose only member is `plan`, a string, or `carriers`, a list of strings.
    /// @return What the body asks for, or the refusal. A member repeated, a member of another name, both members, a `plan` that is not a string,
    /// a `carriers` that is not a list of strings and text after the document are refused.
    [[nodiscard]] std::expected<ScanBody, ScanRequestError> request(std::string_view body) const;

    /// @brief Reads the plan a request names.
    /// @param body The request body: empty or blank, `{}`, or an object whose only member is `plan`, a string.
    /// @return The name of the plan, nothing when the request asks for the configured plan, or the refusal. A member
    /// repeated, a member of another name, a plan that is not a string and text after the document are refused.
    [[nodiscard]] std::expected<std::optional<std::string>, ScanRequestError> plan(std::string_view body) const;
};

} // namespace qvn::delivery
