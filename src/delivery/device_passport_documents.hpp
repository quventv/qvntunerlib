#pragma once

#include <string>
#include <string_view>

#include "application/device_passport.hpp"

namespace qvn::delivery {

/// @brief Writes the JSON documents that describe a device passport.
class DevicePassportDocuments final {
public:
    /// @brief Writes a passport as the version 1 document.
    /// @param passport The passport.
    /// @param library The version of the library that read it.
    /// @return The compact JSON text; a field the probe did not read is `null`, never missing.
    [[nodiscard]] std::string describe(const application::DevicePassport& passport, std::string_view library) const;
};

} // namespace qvn::delivery
