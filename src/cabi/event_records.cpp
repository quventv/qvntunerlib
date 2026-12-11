#include "cabi/event_records.hpp"

#include "cabi/value_codes.hpp"

namespace qvn::cabi {

qvn_scan_event EventRecords::of(const qvntuner::ScanEvent& event) const noexcept
{
    qvn_scan_event record{};
    record.struct_size = sizeof(qvn_scan_event);
    record.finished = event.finished ? 1U : 0U;
    record.outcome = ValueCodes().of(event.outcome);
    record.asked = event.asked;
    record.total = event.total;
    record.services = event.services;
    return record;
}

qvn_lineup_event EventRecords::of(const qvntuner::LineupEvent& event) const noexcept
{
    qvn_lineup_event record{};
    record.struct_size = sizeof(qvn_lineup_event);
    record.origin = ValueCodes().of(event.origin);
    record.channels = event.channels;
    return record;
}

qvn_device_event EventRecords::of(const qvntuner::DeviceEvent& event) const noexcept
{
    qvn_device_event record{};
    record.struct_size = sizeof(qvn_device_event);
    record.change = ValueCodes().of(event.change);
    record.state = ValueCodes().of(event.state);
    record.ordinal = event.ordinal;
    return record;
}

qvn_guide_update_event EventRecords::of(const qvntuner::GuideUpdateEvent& event) const noexcept
{
    qvn_guide_update_event record{};
    record.struct_size = sizeof(qvn_guide_update_event);
    record.change = ValueCodes().of(event.change);
    record.outcome = ValueCodes().of(event.outcome);
    record.events = event.events;
    return record;
}

qvn_lease_event EventRecords::of(const qvntuner::LeaseEvent& event) const noexcept
{
    qvn_lease_event record{};
    record.struct_size = sizeof(qvn_lease_event);
    record.change = ValueCodes().of(event.change);
    record.channel = event.channel;
    record.tuner = event.tuner;
    return record;
}

qvn_tuner_event EventRecords::of(const qvntuner::TunerEvent& event) const noexcept
{
    qvn_tuner_event record{};
    record.struct_size = sizeof(qvn_tuner_event);
    record.use = ValueCodes().of(event.use);
    record.has_channel = event.channel.has_value() ? 1U : 0U;
    record.channel = event.channel.value_or(0);
    record.index = event.index;
    return record;
}

qvn_lagged_event EventRecords::of(const qvntuner::LaggedEvent& event) const noexcept
{
    qvn_lagged_event record{};
    record.struct_size = sizeof(qvn_lagged_event);
    record.missed = event.missed;
    return record;
}

qvn_ended_event EventRecords::of(const qvntuner::EndedEvent& event) const noexcept
{
    qvn_ended_event record{};
    record.struct_size = sizeof(qvn_ended_event);
    record.reason = ValueCodes().of(event.reason);
    return record;
}

} // namespace qvn::cabi