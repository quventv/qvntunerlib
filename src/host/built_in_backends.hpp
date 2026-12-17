#pragma once

#include <expected>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

#include <spdlog/logger.h>

#include "application/log_failure_reporter.hpp"
#include "application/satip_frontend_factory.hpp"
#include "session/backend_catalogue.hpp"

namespace qvn::host {

/// @brief Says what composition does when the decoder cannot be opened, which depends on the system and not on the program.
enum class Composition {
    /// @brief The composition fails with the reason, and the host stops.
    strict,
    /// @brief The backends that need the decoder are recorded as absent with the reason, and the others are added.
    lenient,
};

/// @brief Fills a catalogue with every backend built into this program.
class BuiltInBackends final {
public:
    /// @brief Makes the composition.
    /// @param log Receives the lines of the native bridges and of the streams; null counts each line as a failure.
    explicit BuiltInBackends(std::shared_ptr<spdlog::logger> log) noexcept : log_(std::move(log)) {}

    /// @brief Adds the backends.
    /// @param catalogue The catalogue to fill.
    /// @param failures The optional receiver for escaped native notice failures.
    /// @param how What to do when the decoder cannot be opened.
    /// @return Whether a decoder is available, or why composition failed; a name added twice always fails it.
    [[nodiscard]] std::expected<bool, std::string> add_to(session::BackendCatalogue& catalogue,
        std::shared_ptr<application::LogFailureReporter> failures = {}, Composition how = Composition::strict) const;

    /// @brief Opens runtime roles and verifies the loaded bridge revisions.
    /// @param revision The host's compiled source revision.
    /// @return Success, or a named runtime refusal.
    [[nodiscard]] std::expected<void, std::string> verify_runtime(std::string_view revision) const;

    /// @brief Gets the maker of the SAT>IP frontends built into this program.
    /// @return The maker, which opens nothing until a frontend starts, or null where the program holds no SAT>IP frontend.
    [[nodiscard]] std::shared_ptr<const application::SatIpFrontendFactory> satip_frontends() const;

private:
    /// @brief Receives the lines of the bridges and of the streams.
    std::shared_ptr<spdlog::logger> log_;
};

} // namespace qvn::host