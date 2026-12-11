#pragma once

#include <memory>

#include "application/logo_archive.hpp"

namespace qvn::testing {

/// @brief Makes an archive of logos that keeps its images in memory, for the tests of the frontends.
/// @return The archive, empty.
[[nodiscard]] inline application::LogoArchive memory_logos()
{
    return application::LogoArchive(std::make_unique<application::MemoryLogoStorage>());
}

} // namespace qvn::testing