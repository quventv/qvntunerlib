#include "host/guide_services.hpp"

#include <utility>

#include "delivery/guide_refresh_routes.hpp"
#include "delivery/guide_routes.hpp"
#include "delivery/service_routes.hpp"
#include "domain/contract.hpp"
#include "host/file_guide_persistence.hpp"

namespace qvn::host {

namespace {

/// @brief Gives the parts back after the precondition on their pointers holds, before anything is built on them.
const GuideServices::Parts& checked(const GuideServices::Parts& parts)
{
    QVN_EXPECTS(parts.diagnostics != nullptr && parts.log != nullptr);
    return parts;
}

[[nodiscard]] std::unique_ptr<application::GuidePersistence> persistence_of(const GuideServices::Parts& parts, const GuideServices::Options& options)
{
    if (options.data.empty()) { return std::make_unique<application::DisabledGuidePersistence>(); }
    return std::make_unique<FileGuidePersistence>(options.data, parts.log, FileGuidePersistence::SnapshotWriter{}, GuideSnapshotLimits{.events = options.most_events});
}

} // namespace

GuideServices::GuideServices(const Parts& parts, const Options& options)
    : parts_(checked(parts)), options_(options), persistence_(persistence_of(parts, options)),
      checkpoint_(parts.events, *persistence_, parts.wall, *parts.diagnostics), restored_(checkpoint_.restore()),
      carriers_(parts.lineup), tuners_(parts.sharing),
      refresh_(carriers_, tuners_, parts.reception, parts.events, *parts.diagnostics, parts.steady)
{
}

void GuideServices::start_saving()
{
    if (options_.data.empty() || saver_) { return; }
    saver_.emplace(checkpoint_, parts_.steady, *parts_.diagnostics, options_.save_interval);
}

delivery::NativeApiFrontend::RouteGroups GuideServices::routes()
{
    return {std::make_shared<delivery::ServiceRoutes>(parts_.lineup, parts_.diagnostics),
        std::make_shared<delivery::GuideRoutes>(parts_.lineup, parts_.events, parts_.network, parts_.wall, parts_.diagnostics),
        std::make_shared<delivery::GuideRefreshRoutes>(refresh_, parts_.diagnostics)};
}

} // namespace qvn::host