#pragma once

namespace qvn::adapters {

/// @brief Says whether a pipe that the network does not report for the carrier being read is a refusal.
enum class PipeConfirmation {
    /// @brief A selected pipe the network does not report is accepted.
    not_required,
    /// @brief A selected pipe the network does not report is refused.
    required,
};

} // namespace qvn::adapters