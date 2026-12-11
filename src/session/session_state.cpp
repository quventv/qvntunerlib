#include "session/session_state.hpp"

#include <functional>
#include <optional>
#include <utility>

#include "session/backend_tuners.hpp"
#include "session/error_mapping.hpp"
#include "session/fault_boundary.hpp"
#include "session/value_mapping.hpp"

namespace qvntuner {

Session::State::State(qvn::session::SessionDependencies dependencies, const Options& options, std::shared_ptr<const qvn::application::CarrierPlan> plan)
    : diagnostics(std::move(dependencies.diagnostics).take()),
      clock(std::move(dependencies.clock).take()),
      backend(std::move(dependencies.backend).take()),
      persistence(std::move(dependencies.persistence).take()),
      telemetry(std::move(dependencies.telemetry).take()),
      ids(std::move(dependencies.ids).take()),
      plans(std::move(dependencies.plans).take()),
      default_plan(std::move(plan)),
      probe(std::move(dependencies.probe)),
      satip_frontends(std::move(dependencies.satip_frontends)),
      sharing(backend->tuners(), options.lock_wait),
      events(most_guide_events, *telemetry),
      signal(backend->tuners()),
      wall(std::move(dependencies.wall).take()),
      receptions(backend->reception({.events = events, .signal = signal, .time = network, .clock = *wall, .diagnostics = *diagnostics})),
      inventory(backend->inventory()),
      guide(lineup, events),
      rescan(numbering, std::ref(pause)),
      scans(rescan, sharing, lineup, signal, *persistence, *telemetry, default_plan->groups(),
          qvn::session::BackendTuners(*backend)),
      streams(lineup, sharing, *receptions, *ids, viewer_backlog_bytes),
      guide_refresh(carriers, guide_tuners, *receptions, events, *diagnostics, *clock,
          qvn::application::GuideRefreshJob::Timing{.dwell = dependencies.guide_dwell}),
      log_failures(std::move(dependencies.log_failures)),
      roles{.guide = guide, .lineup = lineup, .scan_control = scans, .scan_plans = scans, .scan_status = scans, .channels = streams,
          .recordings = streams, .multiplexes = streams, .signal = probed, .inventory = *inventory, .probe = probe.get(),
          .satip_frontends = satip_frontends.get(), .plans = *plans,
          .carrier_plan = *default_plan, .backend = *backend, .diagnostics = diagnostics, .events = events, .network = network,
          .wall = *wall, .clock = *clock, .guide_refresh = guide_refresh, .log_failures = log_failures,
          .device_views = directory, .usage = usage, .probes = probes, .event_bus = event_bus},
      watcher([this](bool with_devices) { return snapshot(with_devices); }, [this](const qvntuner::EventBody& body) { event_bus.publish(qvntuner::Event{0, body}); },
          [this] { return event_bus.subscriptions(); }, diagnostics)
{
    streams.observe(relay);
    diagnostics->info("session.opened", "A session is open: {} tuners, {} channels restored.", backend->tuners(), lineup.snapshot().size());
}

std::expected<void, Error> Session::State::start_configured_scan()
{
    diagnostics->debug("session.scan", "A scan of the configured plan was asked.");
    return start_scan(std::nullopt);
}

std::expected<void, Error> Session::State::start_named_scan(std::string_view name)
{
    return qvn::session::FaultBoundary(*diagnostics).refusing("scan start", Error::scan_worker_unavailable, [&]() -> std::expected<void, Error> {
        diagnostics->debug("session.scan", "A scan of a named plan was asked.");
        auto chosen = plans->make(name);
        if (!chosen) { return std::unexpected(qvn::session::ErrorMapping().of(chosen.error())); }
        return start_scan(std::move(*chosen));
    });
}

std::expected<void, Error> Session::State::start_scan(std::optional<std::shared_ptr<const qvn::application::CarrierPlan>> chosen)
{
    return qvn::session::FaultBoundary(*diagnostics).refusing("scan start", Error::scan_worker_unavailable, [&]() -> std::expected<void, Error> {
        const auto started = chosen ? scans.start(std::move(*chosen)) : scans.start();
        if (!started) { return std::unexpected(qvn::session::ErrorMapping().of(started.error())); }
        return {};
    });
}

std::expected<void, Error> Session::State::start_guide_refresh()
{
    return qvn::session::FaultBoundary(*diagnostics).refusing("guide refresh start", Error::guide_refresh_worker_unavailable, [&]() -> std::expected<void, Error> {
        diagnostics->debug("session.guide_refresh", "A refresh of the guide was asked.");
        const auto started = guide_refresh.start();
        if (!started) { return std::unexpected(qvn::session::ErrorMapping().of(started.error())); }
        return {};
    });
}


std::expected<std::vector<qvntuner::Device>, Error> Session::State::device_list()
{
    return qvn::session::FaultBoundary(*diagnostics).refusing("device listing", Error::tuner_failed, [this]() -> std::expected<std::vector<qvntuner::Device>, Error> {
        const auto views = directory.list();
        if (!views) { return std::unexpected(qvn::session::ErrorMapping().of(views.error())); }
        std::vector<qvntuner::Device> devices;
        devices.reserve(views->size());
        for (const auto& view : *views) { devices.push_back(qvn::session::ValueMapping().of(view)); }
        return devices;
    });
}

std::vector<qvntuner::TunerOccupancy> Session::State::tuner_list() const
{
    return qvn::session::FaultBoundary(*diagnostics).falling_back("tuner usage read", std::vector<qvntuner::TunerOccupancy>{}, [this] {
        std::vector<qvntuner::TunerOccupancy> occupancy;
        for (const auto& entry : usage.read()) { occupancy.push_back(qvn::session::ValueMapping().of(entry)); }
        return occupancy;
    });
}

qvn::session::ActivitySnapshot Session::State::snapshot(bool with_devices)
{
    const qvn::session::ValueMapping mapping;
    qvn::session::ActivitySnapshot reading;
    reading.scan = mapping.of(scans.status());
    reading.origin = mapping.of(lineup.origin());
    reading.channels = lineup.size();
    reading.refresh = mapping.of(guide_refresh.status());
    reading.tuners = tuner_list();
    if (with_devices) {
        if (auto devices = device_list()) { reading.devices = std::move(*devices); }
    }
    return reading;
}

Session::State::~State()
{
    // The readers of the state stop first, then the subscriptions end, while everything they may ask of the session still stands.
    watcher.stop();
    probes.stop();
    event_bus.close();
    diagnostics->info("session.closing", "A session is closing.");
    scans.request_stop();
    guide_refresh.request_stop();
    pause.close();
    registry->close_all();
}

} // namespace qvntuner
