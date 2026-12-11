#pragma once

/// @file
/// @brief Defines the health of a session, the document `GET /health` serves.

#include <cstdint>
#include <optional>

#include "qvntuner/error.hpp"
#include "qvntuner/types.hpp"

namespace qvntuner {

/// @brief Tells how a session stands, without asking a tuner.
struct Health {
    /// @brief How the line-up came to be.
    LineupOrigin lineup = LineupOrigin::empty;
    /// @brief Why the last attempt to start a scan was refused; nothing when the last attempt was accepted or none was made.
    std::optional<Error> scan_refusal{};
    /// @brief The lines the log failed to write since the session opened; zero when the session has no log or does not count them.
    std::uint64_t log_failures = 0;
};

} // namespace qvntuner
