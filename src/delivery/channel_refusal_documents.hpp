#pragma once

#include <httplib.h>

#include "application/channel_streams.hpp"
#include "application/requester.hpp"

namespace qvn::delivery {

/// @brief Writes the answer to a channel that did not open: the status its route gives and the stable code in a JSON body.
/// @details A recording lease reads the statuses of the lease routes. A viewer reads those an HDHomeRun client expects: 404 for a
/// channel the line-up does not hold, 409 for an opening that was cancelled, and 503 for every other refusal, busy tuners included.
class ChannelRefusalDocuments final {
public:
    /// @brief Writes the refusal.
    /// @param error The refusal of the application.
    /// @param requester Whose request was refused; a requester that is no recording is read as a viewer.
    /// @param response The HTTP answer to write; its status and body are replaced.
    void write(application::ChannelOpenError error, application::Requester requester, httplib::Response& response) const;

    /// @brief Gets the status a refusal is answered with.
    /// @param error The refusal of the application.
    /// @param requester Whose request was refused.
    /// @return The HTTP status.
    [[nodiscard]] int status_of(application::ChannelOpenError error, application::Requester requester) const noexcept;
};

} // namespace qvn::delivery
