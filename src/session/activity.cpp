#include "session/activity.hpp"

#include <algorithm>

namespace qvn::session {

namespace {

using namespace qvntuner;

void scan_events(const ActivitySnapshot& before, const ActivitySnapshot& after, std::vector<EventBody>& events)
{
    const auto& was = before.scan;
    const auto& now = after.scan;
    const bool ended = !now.running && (was.running || now.generation > was.generation);
    if (ended) {
        events.emplace_back(ScanEvent{true, now.asked, now.total, now.services, now.outcome});
        return;
    }
    const bool moved = now.running != was.running || now.asked != was.asked || now.total != was.total || now.services != was.services;
    if (now.running && moved) { events.emplace_back(ScanEvent{false, now.asked, now.total, now.services, ScanOutcome::none}); }
}

void guide_events(const ActivitySnapshot& before, const ActivitySnapshot& after, std::vector<EventBody>& events)
{
    const auto& was = before.refresh;
    const auto& now = after.refresh;
    if (was.running && !now.running) {
        events.emplace_back(GuideUpdateEvent{GuideChange::refresh_finished, now.events, now.outcome});
        return;
    }
    if (now.events != was.events) { events.emplace_back(GuideUpdateEvent{GuideChange::updated, now.events, GuideRefreshOutcome::none}); }
}

void tuner_events(const ActivitySnapshot& before, const ActivitySnapshot& after, std::vector<EventBody>& events)
{
    const std::size_t shared = std::min(before.tuners.size(), after.tuners.size());
    for (std::size_t at = 0; at < shared; ++at) {
        const auto& was = before.tuners[at];
        const auto& now = after.tuners[at];
        if (was.use != now.use || was.channel != now.channel) { events.emplace_back(TunerEvent{now.index, now.use, now.channel}); }
    }
}

void device_events(const ActivitySnapshot& before, const ActivitySnapshot& after, std::vector<EventBody>& events)
{
    if (!before.devices || !after.devices) { return; }
    for (std::size_t at = 0; at < after.devices->size(); ++at) {
        const auto& now = (*after.devices)[at];
        if (at >= before.devices->size()) {
            events.emplace_back(DeviceEvent{DeviceChange::added, at, now.state});
            continue;
        }
        const auto& was = (*before.devices)[at];
        if (was.state == now.state) { continue; }
        if (was.state == DeviceState::removed) {
            events.emplace_back(DeviceEvent{DeviceChange::added, at, now.state});
        } else if (now.state == DeviceState::removed) {
            events.emplace_back(DeviceEvent{DeviceChange::removed, at, now.state});
        } else {
            events.emplace_back(DeviceEvent{DeviceChange::state, at, now.state});
        }
    }
}

} // namespace

std::vector<qvntuner::EventBody> ActivityDiff::between(const ActivitySnapshot& before, const ActivitySnapshot& after)
{
    std::vector<qvntuner::EventBody> events;
    scan_events(before, after, events);
    if (before.origin != after.origin || before.channels != after.channels) {
        events.emplace_back(qvntuner::LineupEvent{after.origin, after.channels});
    }
    guide_events(before, after, events);
    tuner_events(before, after, events);
    device_events(before, after, events);
    return events;
}

} // namespace qvn::session
