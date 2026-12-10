#include "host/teletext_services.hpp"

#include <stdexcept>
#include <utility>

namespace qvn::host {

namespace {

/// @brief Gives the diagnostics port of the parts, refusing a null one before anything is built on it.
application::Diagnostics& checked(const TeletextServices::Parts& parts)
{
    if (!parts.diagnostics || !parts.log) { throw std::invalid_argument("teletext services diagnostics"); }
    return *parts.diagnostics;
}

} // namespace

TeletextServices::TeletextServices(const Parts& parts) : TeletextServices(parts, Options{}) {}

TeletextServices::TeletextServices(const Parts& parts, const Options& options)
    : parts_(parts), options_(options), pids_(parts.lineup), reports_(checked(parts)),
      sessions_(parts.streams, pids_, parts.steady, options.limits, reports_, *parts.diagnostics)
{
}

delivery::NativeApiFrontend::RouteGroups TeletextServices::routes()
{
    return {std::make_shared<delivery::TeletextRoutes>(sessions_, parts_.log, options_.times)};
}

} // namespace qvn::host