#include "application/tuner_usage.hpp"

namespace qvn::application {

namespace {

// A tuner held whole is used for what reserved it; a viewer or a recording cannot reserve one whole, so those two read as free.
[[nodiscard]] constexpr TunerUseKind use_of_reservation(Requester requester) noexcept
{
    switch (requester) {
    case Requester::scan: return TunerUseKind::scanning;
    case Requester::refresh: return TunerUseKind::refreshing;
    case Requester::probe: return TunerUseKind::probing;
    case Requester::viewer:
    case Requester::recording: return TunerUseKind::free;
    }
    return TunerUseKind::free;
}

} // namespace

std::vector<TunerUsage> TunerUsageReader::read() const
{
    const auto slots = sharing_.view();
    const auto activity = activity_.activity();
    std::vector<TunerUsage> usage;
    usage.reserve(slots.size());
    for (std::size_t tuner = 0; tuner < slots.size(); ++tuner) {
        const auto& slot = slots[tuner];
        TunerUsage entry;
        entry.index = tuner;
        entry.device = directory_.ordinal_of_tuner(tuner);
        entry.viewers = slot.viewers;
        entry.leases = slot.recordings;
        if (slot.reservation) {
            entry.use = use_of_reservation(*slot.reservation);
        } else if (slot.recordings > 0) {
            entry.use = TunerUseKind::recording;
        } else if (slot.viewers > 0) {
            entry.use = TunerUseKind::viewing;
        }
        if (tuner < activity.size()) {
            entry.counts = activity[tuner].counts;
            if (entry.use == TunerUseKind::recording || entry.use == TunerUseKind::viewing) { entry.channel = activity[tuner].channel; }
        }
        usage.push_back(entry);
    }
    return usage;
}

} // namespace qvn::application
