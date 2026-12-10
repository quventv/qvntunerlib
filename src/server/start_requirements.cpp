#include "server/start_requirements.hpp"

#include "delivery/route_group.hpp"

namespace qvntuner {

std::expected<AnnouncedTuners, Error> StartRequirements::met(const ServerOptions& options, std::size_t tuners,
    qvn::application::Diagnostics& diagnostics) const
{
    if (!qvn::delivery::BearerToken(options.token).acceptable()) {
        diagnostics.error("server.options", "The token is shorter than {} characters.", qvn::delivery::BearerToken::shortest_secret);
        return std::unexpected(Error::invalid_option);
    }
    if (options.port != 0 && options.port == options.api_port) {
        diagnostics.error("server.options", "Two frontends were asked for the same port.");
        return std::unexpected(Error::invalid_option);
    }
    const auto announced = AnnouncedTuners::of(tuners);
    if (!announced) {
        diagnostics.error("server.options", "A discovery answer names from 1 to 255 tuners, and the backend has {}.", tuners);
        return std::unexpected(Error::invalid_option);
    }
    return *announced;
}

} // namespace qvntuner
