#include "session/session_state.hpp"

#include <functional>
#include <optional>
#include <string>
#include <vector>
#include <utility>

#include "application/carrier_grammar.hpp"
#include "session/backend_tuners.hpp"
#include "session/error_mapping.hpp"
#include "session/fault_boundary.hpp"
#include "session/value_mapping.hpp"

namespace qvntuner {

namespace {

/// @brief Takes the storage of the logos a session was given, or makes the one that keeps them in memory.
/// @param dependencies What the session is made from.
/// @return The storage.
std::unique_ptr<qvn::application::LogoStorage> logo_storage_of(qvn::session::SessionDependencies& dependencies)
{
    if (dependencies.logo_storage) { return std::move(dependencies.logo_storage); }
    return std::make_unique<qvn::application::MemoryLogoStorage>();
}

} // namespace

Session::State::State(qvn::session::SessionDependencies dependencies, const Options& options, std::shared_ptr<const qvn::application::CarrierPlan> plan)
    : diagnostics(std::move(dependencies.diagnostics).take()),
      clock(std::move(dependencies.clock).take()),
      backend(std::move(dependencies.backend).take()),
      persistence(std::move(dependencies.persistence).take()),
      telemetry(std::move(dependencies.telemetry).take()),
      ids(std::move(dependencies.ids).take()),
      plans(std::move(dependencies.plans).take()),
      default_plan(std::move(plan)),
      lock_wait(options.lock_wait),
      logos(logo_storage_of(dependencies), diagnostics),
      probe(std::move(dependencies.probe)),
      satip_frontends(std::move(dependencies.satip_frontends)),
      sharing(backend->tuners(), options.lock_wait),
      events(most_guide_events, *telemetry),
      signal(backend->tuners()),
      wall(std::move(dependencies.wall).take()),
      receptions(backend->reception({.events = events, .signal = signal, .time = network, .clock = *wall, .diagnostics = *diagnostics})),
      inventory(backend->inventory()),
      scanning(qvn::session::SessionScans::Sources{lineup, sharing, signal, *persistence, *telemetry, *default_plan, *backend, *receptions, events, *diagnostics,
          *clock, qvn::application::GuideRefreshJob::Timing{.dwell = dependencies.guide_dwell}}),
      streaming(qvn::session::SessionStreams::Sources{lineup, sharing, *receptions, *ids, *clock, *diagnostics, dependencies.lease_now, dependencies.lease_grace}),
      log_failures(std::move(dependencies.log_failures)),
      observation(qvn::session::SessionObservation::Sources{*inventory, sharing, signal, *receptions, streaming.streams, *clock}, diagnostics,
          [this](qvn::session::ActivityDepth depth) { return snapshot(depth); }, dependencies.activity_timing),
      roles{.guide = scanning.guide, .lineup = lineup, .scan_control = scanning.scans, .scan_plans = scanning.scans, .scan_status = scanning.scans, .channels = streaming.streams,
          .recordings = streaming.streams, .multiplexes = streaming.streams, .signal = observation.probed, .inventory = *inventory, .probe = probe.get(),
          .satip_frontends = satip_frontends.get(), .teletext = streaming.teletext, .logos = logos, .plans = *plans,
          .carrier_plan = *default_plan, .backend = *backend, .diagnostics = diagnostics, .events = events, .network = network,
          .wall = *wall, .clock = *clock, .guide_refresh = scanning.guide_refresh, .log_failures = log_failures, .lock_wait = lock_wait,
          .device_views = observation.directory, .usage = observation.usage, .probes = observation.probes, .event_bus = observation.event_bus}
{
    streaming.streams.observe(observation.relay);
    streaming.streams.log_to(diagnostics);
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
        return start_scan(ChosenPlan{std::move(*chosen), qvn::application::ScanSource{qvn::application::ScanOrigin::named_plan, std::string(name)}});
    });
}

std::expected<void, Error> Session::State::start_chosen_carriers(const ChosenCarriers& chosen)
{
    return qvn::session::FaultBoundary(*diagnostics).refusing("scan start", Error::scan_worker_unavailable, [&]() -> std::expected<void, Error> {
        std::vector<std::string> texts;
        for (const auto& carrier : chosen.carriers()) { texts.push_back(carrier.text()); }
        auto plan = qvn::application::ExplicitCarrierPlan::choose(texts);
        if (!plan) {
            diagnostics->warning("session.chosen_carriers_refused", "A request of {} chosen carriers was refused.", texts.size());
            return std::unexpected(Error::invalid_carrier);
        }
        diagnostics->info("session.chosen_carriers", "A scan of {} chosen carriers was accepted.", texts.size());
        return start_scan(ChosenPlan{std::make_shared<const qvn::application::ExplicitCarrierPlan>(std::move(*plan)),
            qvn::application::ScanSource{qvn::application::ScanOrigin::chosen_carriers, {}}});
    });
}

std::expected<void, Error> Session::State::start_scan(std::optional<ChosenPlan> chosen)
{
    return qvn::session::FaultBoundary(*diagnostics).refusing("scan start", Error::scan_worker_unavailable, [&]() -> std::expected<void, Error> {
        const auto started = chosen ? scanning.scans.start(std::move(chosen->plan), std::move(chosen->source)) : scanning.scans.start();
        if (!started) { return std::unexpected(qvn::session::ErrorMapping().of(started.error())); }
        return {};
    });
}

std::expected<qvn::application::teletext::TeletextLease, Error> Session::State::open_teletext(std::uint32_t channel)
{
    auto lease = streaming.teletext.acquire(channel);
    if (!lease) { return std::unexpected(qvn::session::ErrorMapping().of(lease.error())); }
    return std::move(*lease);
}

std::expected<void, Error> Session::State::start_guide_refresh()
{
    return qvn::session::FaultBoundary(*diagnostics).refusing("guide refresh start", Error::guide_refresh_worker_unavailable, [&]() -> std::expected<void, Error> {
        diagnostics->debug("session.guide_refresh", "A refresh of the guide was asked.");
        const auto started = scanning.guide_refresh.start();
        if (!started) { return std::unexpected(qvn::session::ErrorMapping().of(started.error())); }
        return {};
    });
}


qvn::session::ActivitySnapshot Session::State::snapshot(qvn::session::ActivityDepth depth)
{
    const qvn::session::ValueMapping mapping;
    qvn::session::ActivitySnapshot reading;
    reading.scan = mapping.of(scanning.scans.status());
    reading.origin = mapping.of(lineup.origin());
    reading.channels = lineup.size();
    reading.refresh = mapping.of(scanning.guide_refresh.status());
    reading.tuners = observation.tuners();
    if (depth == qvn::session::ActivityDepth::with_devices) {
        if (auto devices = observation.devices()) { reading.devices = std::move(*devices); }
    }
    return reading;
}

Session::State::~State()
{
    // Readers stop first, then subscriptions end, while the session stands.
    observation.stop();
    // The opener tells the relay nothing more.
    streaming.retire_opener();
    streaming.end_subscriptions();
    diagnostics->info("session.closing", "A session is closing.");
    scanning.stop();
    streaming.close_streams();
}

} // namespace qvntuner
