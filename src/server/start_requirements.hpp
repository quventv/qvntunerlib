#pragma once

#include <expected>

#include "application/diagnostics.hpp"
#include "qvntuner/error.hpp"
#include "qvntuner/server.hpp"
#include "server/announced_tuners.hpp"

namespace qvntuner {

/// @brief Checks the options of a server against the backend before any frontend is made.
class StartRequirements final {
public:
    /// @brief Checks the secret, the ports and the number of tuners.
    /// @param options The options of the server.
    /// @param tuners The number of tuners of the backend.
    /// @param diagnostics The port that receives the reason of a refusal.
    /// @return The number of tuners a discovery answer names, or `Error::invalid_option` for a token that is set and shorter
    /// than the token accepts, one port asked for two frontends, or a backend with no tuner or with more than 255.
    [[nodiscard]] std::expected<AnnouncedTuners, Error> met(const ServerOptions& options, std::size_t tuners,
        qvn::application::Diagnostics& diagnostics) const;
};

} // namespace qvntuner
