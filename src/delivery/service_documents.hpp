#pragma once

#include <string>
#include <vector>

#include "application/channel_numbering.hpp"
#include "application/logo_archive.hpp"
#include "domain/service_details.hpp"

namespace qvn::delivery {

/// @brief Writes what a service is and carries as JSON for the native interface and for HDHomeRun clients.
class ServiceDocuments final {
public:
    /// @brief Writes one entry of the line-up.
    /// @param listed The numbered service.
    /// @param logos Says which logo the service has.
    /// @return A JSON object with the identity of the service, the summary of its description and its `logo`.
    [[nodiscard]] std::string entry(const application::NumberedService& listed, const application::LogoCatalogue& logos) const;

    /// @brief Writes one channel with the type and the streams of its service.
    /// @param listed The numbered service.
    /// @param logos Says which logo the service has.
    /// @return The members of the line-up entry, then `serviceType` and `components`; `components` is `null` when the programme map was not read.
    [[nodiscard]] std::string channel(const application::NumberedService& listed, const application::LogoCatalogue& logos) const;

    /// @brief Writes the members an HDHomeRun line-up entry gains from a description.
    /// @param details The description.
    /// @return The members, each as `"Name":value`, in the order `VideoCodec`, `AudioCodec`, `HD`, `DRM`; a fact the description lacks is left
    /// out. Whoever writes the entry puts the commas.
    [[nodiscard]] std::vector<std::string> hdhomerun(const domain::ServiceDetails& details) const;

private:
    /// @brief Writes the members every entry has, without the braces.
    /// @param listed The numbered service.
    /// @param logos Says which logo the service has.
    /// @return The members, separated by commas.
    [[nodiscard]] std::string members(const application::NumberedService& listed, const application::LogoCatalogue& logos) const;
};

} // namespace qvn::delivery
