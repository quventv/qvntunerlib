#pragma once

#include <expected>
#include <memory>
#include <string>
#include <string_view>

#include "application/log_failure_reporter.hpp"
#include "session/backend_catalogue.hpp"

namespace qvn::host {

/// @brief Fills a catalogue with every backend built into this program.
class BuiltInBackends final {
public:
    /// @brief Adds the backends.
    /// @param catalogue The catalogue to fill.
    /// @param failures The optional receiver for escaped native notice failures.
    /// @return Whether a decoder is available, or why composition failed.
    [[nodiscard]] std::expected<bool, std::string> add_to(session::BackendCatalogue& catalogue,
        std::shared_ptr<application::LogFailureReporter> failures = {}) const;

    /// @brief Opens runtime roles and verifies the loaded bridge revisions.
    /// @param revision The host's compiled source revision.
    /// @return Success, or a named runtime refusal.
    [[nodiscard]] std::expected<void, std::string> verify_runtime(std::string_view revision) const;
};

} // namespace qvn::host