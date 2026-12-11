#include "server/teletext_services.hpp"

#include <utility>

#include "domain/contract.hpp"

namespace qvn::server {

namespace {

/// @brief Checks the port of the parts before anything is built on it.
/// @param parts The parts.
/// @return A copy of the parts.
/// @pre The diagnostics port is not null.
TeletextServices::Parts required(const TeletextServices::Parts& parts)
{
    QVN_EXPECTS(parts.diagnostics != nullptr);
    return parts;
}

} // namespace

TeletextServices::TeletextServices(const Parts& parts) : TeletextServices(parts, Options{}) {}

TeletextServices::TeletextServices(const Parts& parts, const Options& options)
    : parts_(required(parts)), times_(options.times), pids_(parts.lineup), reports_(*parts_.diagnostics),
      sessions_(parts.streams, pids_, parts.steady, options.limits, reports_, *parts_.diagnostics)
{
}

delivery::NativeApiFrontend::RouteGroups TeletextServices::routes()
{
    QVN_EXPECTS(!routes_made_);
    routes_made_ = true;
    return {std::make_shared<delivery::TeletextRoutes>(sessions_, parts_.diagnostics, times_)};
}

} // namespace qvn::server