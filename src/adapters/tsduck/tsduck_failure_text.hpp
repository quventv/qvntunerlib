#pragma once

#include <format>
#include <optional>
#include <string>
#include <string_view>

#include "application/tuner.hpp"

namespace qvn::adapters {

/// @brief Writes and reads the text of a stream failure that a bridge keeps for its client.
/// @details The text is the code of the failure and, after `: `, what the receiver said when it said anything.
class FailureText final {
public:
    /// @brief Writes the text of a failure.
    /// @param reason The failure.
    /// @param detail What the receiver said; empty when it said nothing.
    /// @return The code of the failure, followed by `: ` and the detail when there is one.
    /// @exception std::bad_alloc The text could not be allocated.
    [[nodiscard]] std::string write(application::TunerError reason, std::string_view detail) const
    {
        return detail.empty() ? std::string(application::code_of(reason)) : std::format("{}: {}", application::code_of(reason), detail);
    }

    /// @brief Reads the failure a text names.
    /// @param text A text `write` made, or a bare code.
    /// @return The failure, or nothing when the text does not begin with a code.
    [[nodiscard]] std::optional<application::TunerError> reason_of(std::string_view text) const noexcept
    {
        return application::tuner_error_of(text.substr(0, text.find(": ")));
    }
};

} // namespace qvn::adapters
