#pragma once

/// @file
/// @brief Declares the function that names the version of the library.

#include <string_view>

#include "qvntuner/export.hpp"

namespace qvntuner {

/// @brief Gets the version of the library.
/// @return A Semantic Versioning text, with static storage.
[[nodiscard]] QVNTUNER_API std::string_view version() noexcept;

} // namespace qvntuner
