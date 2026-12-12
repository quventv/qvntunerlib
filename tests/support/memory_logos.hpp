#pragma once

#include <memory>

#include "application/logo_archive.hpp"
#include "application/silent_diagnostics.hpp"

namespace qvn::testing {

/// @brief Makes an archive of logos that keeps its images in memory, for the tests of the frontends.
/// @return The archive, empty.
[[nodiscard]] inline application::LogoArchive memory_logos()
{
    return application::LogoArchive(std::make_unique<application::MemoryLogoStorage>(), std::make_shared<application::SilentDiagnostics>());
}

} // namespace qvn::testing
