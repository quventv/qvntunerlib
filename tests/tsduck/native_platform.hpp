#pragma once

#include <memory>

#include "adapters/tsduck/tsduck_platform.hpp"
#if defined(_WIN32)
#include "adapters/bda/bda_vendor_extensions.hpp"
#endif

namespace qvn::testing {

/// @brief The platform of this system, with the registry it reads from, which must outlive it.
struct NativePlatform {
#if defined(_WIN32)
    /// @brief The vendor extensions of this machine.
    adapters::BdaVendorExtensions registry;
    /// @brief The platform.
    std::shared_ptr<const adapters::TsduckPlatform> value = adapters::TsduckPlatform::create(registry);
#else
    /// @brief The platform.
    std::shared_ptr<const adapters::TsduckPlatform> value = adapters::TsduckPlatform::create();
#endif
};

} // namespace qvn::testing
