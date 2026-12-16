#include "session/session_observation.hpp"

#include <utility>

#include "session/error_mapping.hpp"
#include "session/fault_boundary.hpp"
#include "session/value_mapping.hpp"

namespace qvn::session {

SessionObservation::SessionObservation(const Sources& sources, std::shared_ptr<application::Diagnostics> diagnostics_given, ActivityWatcher::Reader reader,
    ActivityTiming timing)
    : diagnostics(std::move(diagnostics_given)),
      directory(sources.inventory, sources.sharing, sources.signal, sources.clock),
      event_bus(diagnostics, subscription_limit, subscription_queue, application::launch_system_thread, [this] { watcher.wake(); }),
      relay(event_bus, directory),
      usage(sources.sharing, sources.streams, directory),
      probes(sources.sharing, sources.receptions, sources.signal, *diagnostics, sources.clock),
      probed(sources.signal, probes),
      watcher(std::move(reader), [this](const qvntuner::EventBody& body) { event_bus.publish(qvntuner::Event{0, body}); },
          [this] { return event_bus.subscriptions(); }, diagnostics, timing)
{
    directory.log_to(*diagnostics);
}

SessionObservation::~SessionObservation()
{
    stop();
}

void SessionObservation::stop() noexcept
{
    watcher.stop();
    probes.stop();
    event_bus.close();
}

std::expected<std::vector<qvntuner::Device>, qvntuner::Error> SessionObservation::devices() const
{
    return FaultBoundary(*diagnostics).refusing("device listing", qvntuner::Error::tuner_failed, [this]() -> std::expected<std::vector<qvntuner::Device>, qvntuner::Error> {
        const auto views = directory.list();
        if (!views) { return std::unexpected(ErrorMapping().of(views.error())); }
        std::vector<qvntuner::Device> listed;
        listed.reserve(views->size());
        for (const auto& view : *views) { listed.push_back(ValueMapping().of(view)); }
        return listed;
    });
}

std::vector<qvntuner::TunerOccupancy> SessionObservation::tuners() const
{
    return FaultBoundary(*diagnostics).falling_back("tuner usage read", std::vector<qvntuner::TunerOccupancy>{}, [this] {
        std::vector<qvntuner::TunerOccupancy> occupancy;
        for (const auto& entry : usage.read()) { occupancy.push_back(ValueMapping().of(entry)); }
        return occupancy;
    });
}

} // namespace qvn::session