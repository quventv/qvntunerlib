#pragma once

#include <cstddef>
#include <span>
#include <string>
#include <string_view>

#include "application/channel_numbering.hpp"
#include "application/scan_control.hpp"

namespace qvn::delivery {

/// @brief Describes the tuner device an HDHomeRun client is told it found.
struct DeviceIdentity {
    /// @brief The eight hexadecimal digits a client keeps the device by.
    std::string device_id;
    /// @brief The name a person reads.
    std::string friendly_name;
    /// @brief The address clients reach the device at, without a trailing slash.
    std::string base_url;
    /// @brief The tuners the device shares.
    std::size_t tuner_count;
};

/// @brief Writes the documents an HDHomeRun client reads from a tuner device.
class HdHomeRunDocuments final {
public:
    /// @brief Writes `discover.json`.
    /// @param device The device.
    /// @return The document, in UTF-8; its firmware version is the version of the product.
    [[nodiscard]] std::string discover(const DeviceIdentity& device) const;

    /// @brief Writes `lineup.json`.
    /// @param device The device.
    /// @param services The numbered services, in the order they are listed.
    /// @return The document, in UTF-8: each service under its number, named as announced or by its
    /// identifiers when it announces no name, and streamed from `/auto/v<number>`.
    [[nodiscard]] std::string lineup(const DeviceIdentity& device, std::span<const application::NumberedService> services) const;

    /// @brief Writes `lineup_status.json`.
    /// @param scan Where the scan of the device stands.
    /// @return The document, in UTF-8: the share of the band asked and the services found while a scan runs,
    /// the antenna source otherwise.
    [[nodiscard]] std::string lineup_status(const application::ScanStatus& scan) const;
};

} // namespace qvn::delivery