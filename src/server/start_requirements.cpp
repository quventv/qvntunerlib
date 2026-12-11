#include "server/start_requirements.hpp"

#include <algorithm>
#include <cstdint>
#include <vector>

#include "delivery/route_group.hpp"

namespace qvntuner {

namespace {

/// @brief Tells whether two frontends were asked for the same port; zero asks for a free one and repeats freely.
/// @param options What the frontends are made from.
/// @return `true` when a port other than zero is asked for twice.
bool asks_one_port_twice(const ServerOptions& options)
{
    std::vector<std::uint16_t> ports{options.port, options.api_port};
    if (options.satip.has_value()) {
        ports.push_back(options.satip->rtsp_port);
        ports.push_back(options.satip->description_port);
    }
    std::erase(ports, std::uint16_t{0});
    std::ranges::sort(ports);
    return std::ranges::adjacent_find(ports) != ports.end();
}

} // namespace

std::expected<AnnouncedTuners, Error> StartRequirements::met(const ServerOptions& options, std::size_t tuners,
    qvn::application::Diagnostics& diagnostics) const
{
    if (!qvn::delivery::BearerToken(options.token).acceptable()) {
        diagnostics.error("server.options", "The token is shorter than {} characters.", qvn::delivery::BearerToken::shortest_secret);
        return std::unexpected(Error::invalid_option);
    }
    if (asks_one_port_twice(options)) {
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
