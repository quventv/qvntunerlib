#pragma once

#include "application/diagnostics.hpp"

namespace qvn::application {

/// @brief Takes no line, for a component run with nobody to read its diagnostics: a fuzz harness, a benchmark.
/// @details It reports no level as enabled, so no line is formatted.
class SilentDiagnostics final : public Diagnostics {
public:
    /// @inheritdoc
    [[nodiscard]] bool enabled(DiagnosticLevel) const noexcept override { return false; }

protected:
    /// @inheritdoc
    void write(DiagnosticLevel, std::string_view, std::string_view) noexcept override {}
};

} // namespace qvn::application