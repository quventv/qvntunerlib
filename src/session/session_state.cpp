#include "session/session_state.hpp"

#include <thread>
#include <utility>

namespace qvntuner {

Session::State::State(qvn::session::SessionDependencies dependencies, const Options& options, std::shared_ptr<const qvn::application::CarrierPlan> plan)
    : log(std::move(dependencies.log)),
      backend(std::move(dependencies.backend)),
      persistence(std::move(dependencies.persistence)),
      telemetry(std::move(dependencies.telemetry)),
      ids(std::move(dependencies.ids)),
      plans(std::move(dependencies.plans)),
      default_plan(std::move(plan)),
      probe(std::move(dependencies.probe)),
      sharing(backend->tuners(), options.lock_wait),
      events(most_guide_events, *telemetry),
      signal(backend->tuners()),
      receptions(backend->reception(events, signal)),
      inventory(backend->inventory()),
      guide(lineup, events),
      rescan(numbering, [] { std::this_thread::sleep_for(busy_wait); }),
      scans(rescan, sharing, lineup, signal, *persistence, *telemetry, default_plan->groups(),
          [raw = backend.get()](std::size_t tuner) { return raw->tuner(tuner); }),
      streams(lineup, sharing, *receptions, *ids, viewer_backlog_bytes),
      roles{guide, lineup, scans, scans, scans, streams, streams, streams, signal, *inventory, probe.get(), *plans, *default_plan, *backend, *log}
{
    lineup.replace_restored(persistence->load());
}

Session::State::~State()
{
    registry->close_all();
}

} // namespace qvntuner
