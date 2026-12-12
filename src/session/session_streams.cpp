#include "session/session_streams.hpp"

namespace qvn::session {

SessionStreams::SessionStreams(const Sources& sources)
    : streams(sources.lineup, sources.sharing, sources.receptions, sources.ids, viewer_backlog_bytes,
          sources.lease_now ? sources.lease_now : application::TunedChannelStreams::Now(application::TunedChannelStreams::Clock::now), sources.lease_grace),
      teletext_pids(sources.lineup),
      teletext_reports(sources.diagnostics),
      teletext(streams, teletext_pids, sources.clock, application::teletext::TeletextSessionLimits{}, teletext_reports, sources.diagnostics)
{
}

} // namespace qvn::session