#include "session/session_state.hpp"

#include <functional>
#include <optional>
#include <utility>

#include "session/backend_tuners.hpp"
#include "session/error_mapping.hpp"
#include "session/fault_boundary.hpp"

namespace qvntuner {

Session::State::State(qvn::session::SessionDependencies dependencies, const Options& options, std::shared_ptr<const qvn::application::CarrierPlan> plan)
    : log(std::move(dependencies.log).take()),
      backend(std::move(dependencies.backend).take()),
      persistence(std::move(dependencies.persistence).take()),
      telemetry(std::move(dependencies.telemetry).take()),
      ids(std::move(dependencies.ids).take()),
      plans(std::move(dependencies.plans).take()),
      default_plan(std::move(plan)),
      probe(std::move(dependencies.probe)),
      sharing(backend->tuners(), options.lock_wait),
      events(most_guide_events, *telemetry),
      signal(backend->tuners()),
      receptions(backend->reception(events, signal)),
      inventory(backend->inventory()),
      guide(lineup, events),
      rescan(numbering, std::ref(pause)),
      scans(rescan, sharing, lineup, signal, *persistence, *telemetry, default_plan->groups(),
          qvn::session::BackendTuners(*backend)),
      streams(lineup, sharing, *receptions, *ids, viewer_backlog_bytes),
      roles{.guide = guide, .lineup = lineup, .scan_control = scans, .scan_plans = scans, .scan_status = scans, .channels = streams,
          .recordings = streams, .multiplexes = streams, .signal = signal, .inventory = *inventory, .probe = probe.get(), .plans = *plans,
          .carrier_plan = *default_plan, .backend = *backend, .log = log}
{
    lineup.replace_restored(persistence->load());
}

std::expected<void, Error> Session::State::start_configured_scan()
{
    return start_scan(std::nullopt);
}

std::expected<void, Error> Session::State::start_named_scan(std::string_view name)
{
    return qvn::session::FaultBoundary(log).refusing("scan start", Error::scan_worker_unavailable, [&]() -> std::expected<void, Error> {
        auto chosen = plans->make(name);
        if (!chosen) { return std::unexpected(qvn::session::ErrorMapping().of(chosen.error())); }
        return start_scan(std::move(*chosen));
    });
}

std::expected<void, Error> Session::State::start_scan(std::optional<std::shared_ptr<const qvn::application::CarrierPlan>> chosen)
{
    return qvn::session::FaultBoundary(log).refusing("scan start", Error::scan_worker_unavailable, [&]() -> std::expected<void, Error> {
        const auto started = chosen ? scans.start(std::move(*chosen)) : scans.start();
        if (!started) { return std::unexpected(qvn::session::ErrorMapping().of(started.error())); }
        return {};
    });
}

std::expected<std::vector<qvn::application::TunerDevice>, Error> Session::State::inventory_entries() const
{
    return qvn::session::FaultBoundary(log).refusing("device enumeration", Error::tuner_failed, [this]() -> std::expected<std::vector<qvn::application::TunerDevice>, Error> {
        auto listed = inventory->list();
        if (!listed) { return std::unexpected(qvn::session::ErrorMapping().of(listed.error())); }
        return std::move(*listed);
    });
}

Session::State::~State()
{
    scans.request_stop();
    pause.wake();
    registry->close_all();
}

} // namespace qvntuner
