#include "session/session_scans.hpp"

#include "session/backend_tuners.hpp"

namespace qvn::session {

SessionScans::SessionScans(const Sources& sources)
    : restore(sources.lineup, sources.persistence),
      guide(sources.lineup, sources.events, sources.diagnostics),
      pause(busy_wait, sources.clock),
      rescan(numbering, std::ref(pause)),
      scans(rescan, sources.sharing, sources.lineup, sources.signal, sources.persistence, sources.telemetry, sources.plan.groups(),
          BackendTuners(sources.backend)),
      carriers(sources.lineup),
      guide_tuners(sources.sharing),
      guide_refresh(carriers, guide_tuners, sources.receptions, sources.events, sources.diagnostics, sources.clock, sources.refresh_timing)
{
    scans.log_to(sources.diagnostics);
}

SessionScans::~SessionScans()
{
    stop();
}

void SessionScans::stop() noexcept
{
    scans.request_stop();
    guide_refresh.request_stop();
    pause.close();
}

} // namespace qvn::session