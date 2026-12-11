#pragma once

#include <string>
#include <string_view>

#include "application/device_passport.hpp"
#include "application/device_views.hpp"

namespace qvn::delivery {

/// @brief Writes the JSON documents that describe a device passport.
class DevicePassportDocuments final {
public:
    /// @brief Writes a passport as the version 1 document.
    /// @param passport The passport.
    /// @param library The version of the library that read it.
    /// @param status What the device is doing, which the document of the device carries as `state`.
    /// @param link How the device is connected, which the document of the device carries as `connection`.
    /// @return The compact JSON text; a field the probe did not read is `null`, never missing.
    [[nodiscard]] std::string describe(const application::DevicePassport& passport, std::string_view library,
        application::DeviceStatus status = application::DeviceStatus::ready, application::DeviceLink link = application::DeviceLink::unknown) const;
};

} // namespace qvn::delivery
