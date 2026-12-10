#pragma once

#include <expected>

#include "qvntuner/error.hpp"
#include "qvntuner/qvntuner.h"

namespace qvn::cabi {

/// @brief Turns the errors of the C++ interface into the statuses of the C interface, and a status into its stable code.
/// @details The statuses of the library are the values of `qvntuner::Error` plus one, so the C++ enumeration is the one table and
/// the HTTP interface writes the same codes. The constants of the header are checked against it when this file is compiled.
class Statuses final {
public:
    /// @brief Gets the status of an error.
    /// @param error The error.
    /// @return The positive status with the same meaning.
    [[nodiscard]] qvn_status of(qvntuner::Error error) const noexcept;

    /// @brief Gets the status of the result of an operation.
    /// @param result The result.
    /// @return `QVN_STATUS_OK`, or the status of its error.
    [[nodiscard]] qvn_status of(const std::expected<void, qvntuner::Error>& result) const noexcept;

    /// @brief Gets the stable code of a status.
    /// @param status The status.
    /// @return The code, with static storage and a zero byte after it.
    [[nodiscard]] const char* code_of(qvn_status status) const noexcept;
};

} // namespace qvn::cabi