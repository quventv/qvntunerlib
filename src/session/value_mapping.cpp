#include "session/value_mapping.hpp"

#include <string>
#include <utility>

namespace qvn::session {

namespace {

std::optional<qvntuner::SignalMeasure> measure_of(const std::optional<application::SignalMeasure>& measure, const ValueMapping& mapping)
{
    if (!measure) { return std::nullopt; }
    return qvntuner::SignalMeasure{measure->value, mapping.of(measure->unit)};
}

} // namespace

qvntuner::Channel ValueMapping::of(const application::Channel& channel) const
{
    const auto& service = channel.numbered.service;
    return qvntuner::Channel{channel.numbered.number, service.name, service.original_network, service.transport_stream,
        service.service.value(), channel.carrier ? channel.carrier->frequency().hertz() : 0};
}

qvntuner::LineupOrigin ValueMapping::of(application::LineupOrigin origin) const noexcept
{
    using application::LineupOrigin;
    switch (origin) {
    case LineupOrigin::empty: return qvntuner::LineupOrigin::empty;
    case LineupOrigin::restored: return qvntuner::LineupOrigin::restored;
    case LineupOrigin::scanned: return qvntuner::LineupOrigin::scanned;
    }
    return qvntuner::LineupOrigin::empty;
}

qvntuner::ScanOutcome ValueMapping::of(application::ScanOutcome outcome) const noexcept
{
    using application::ScanOutcome;
    switch (outcome) {
    case ScanOutcome::none: return qvntuner::ScanOutcome::none;
    case ScanOutcome::completed: return qvntuner::ScanOutcome::completed;
    case ScanOutcome::interrupted: return qvntuner::ScanOutcome::interrupted;
    case ScanOutcome::nothing_found: return qvntuner::ScanOutcome::nothing_found;
    }
    return qvntuner::ScanOutcome::none;
}

qvntuner::ScanStatus ValueMapping::of(const application::ScanStatus& status) const
{
    qvntuner::ScanStatus mapped;
    mapped.running = status.running;
    mapped.asked = status.asked;
    mapped.total = status.total;
    mapped.services = status.services;
    mapped.outcome = of(status.outcome);
    mapped.resumed_from = status.resumed_from;
    mapped.band.reserve(status.band.size());
    for (const auto& entry : status.band) { mapped.band.push_back({entry.frequency.hertz(), entry.channels}); }
    mapped.preview = status.preview;
    mapped.generation = status.generation;
    return mapped;
}

qvntuner::SignalMeasure::Unit ValueMapping::of(application::SignalUnit unit) const noexcept
{
    using application::SignalUnit;
    switch (unit) {
    case SignalUnit::counter: return qvntuner::SignalMeasure::Unit::counter;
    case SignalUnit::percent: return qvntuner::SignalMeasure::Unit::percent;
    case SignalUnit::millidecibel: return qvntuner::SignalMeasure::Unit::millidecibel;
    }
    return qvntuner::SignalMeasure::Unit::counter;
}

std::optional<qvntuner::SignalReading> ValueMapping::of(std::size_t tuner, const std::optional<application::SignalReading>& reading) const
{
    if (!reading) { return std::nullopt; }
    return qvntuner::SignalReading{tuner, reading->locked, measure_of(reading->strength, *this), measure_of(reading->noise_ratio, *this),
        measure_of(reading->quality, *this)};
}

qvntuner::Device ValueMapping::of(const application::TunerDevice& device) const
{
    return qvntuner::Device{device.name, device.detail, device.systems, device.vendor_id, device.product_id};
}

namespace {

std::optional<qvntuner::Range> range_of(const std::optional<application::ValueRange>& range)
{
    if (!range) { return std::nullopt; }
    return qvntuner::Range{range->min, range->max};
}

std::optional<std::string> failure_code(const std::optional<application::TunerError>& failure)
{
    if (!failure) { return std::nullopt; }
    return std::string(application::code_of(*failure));
}

std::optional<std::string> text_of(const std::optional<application::DeviceText>& text)
{
    if (!text) { return std::nullopt; }
    return std::string(text->view());
}

} // namespace

qvntuner::Passport ValueMapping::of(const application::DevicePassport& passport) const
{
    qvntuner::Passport mapped;
    mapped.schema = application::DevicePassport::schema;
    mapped.platform = std::string(application::code_of(passport.platform));
    mapped.ordinal = passport.device.ordinal;
    mapped.vendor_id = passport.device.vendor_id;
    mapped.product_id = passport.device.product_id;
    mapped.model = std::string(passport.device.model.view());
    mapped.driver_name = text_of(passport.device.driver.name);
    mapped.driver_version = text_of(passport.device.driver.version);
    for (const auto& system : passport.systems) {
        qvntuner::PassportSystem each;
        each.name = std::string(application::code_of(system.system));
        each.frequency_hz = range_of(system.frequency_hertz);
        each.symbol_rate = range_of(system.symbol_rate);
        each.bandwidths_hz = system.bandwidths_hertz;
        for (const auto modulation : system.modulations) { each.modulations.emplace_back(application::code_of(modulation)); }
        each.features = {system.features.multiple_plp, system.features.diseqc, system.features.fec_auto};
        mapped.systems.push_back(std::move(each));
    }
    for (const auto& measure : passport.measures) {
        mapped.measures.push_back({std::string(application::code_of(measure.kind)), std::string(application::code_of(measure.unit)),
            std::string(application::code_of(measure.scale)), std::string(application::code_of(measure.source))});
    }
    mapped.shared_demodulator_group = passport.shared_demodulator_group;
    for (const auto& step : passport.steps) {
        mapped.steps.push_back({std::string(application::code_of(step.step)), std::string(application::code_of(step.result)), failure_code(step.code)});
    }
    for (const auto notice : passport.notices) { mapped.notices.emplace_back(application::code_of(notice)); }
    if (passport.trial) {
        mapped.trial = qvntuner::PassportTrial{std::string(application::code_of(passport.trial->system)), passport.trial->frequency_hertz,
            failure_code(passport.trial->failure), passport.trial->lock_millis};
    }
    return mapped;
}

qvntuner::StreamEnd ValueMapping::of(application::StreamEnd end) const noexcept
{
    using application::StreamEnd;
    switch (end) {
    case StreamEnd::source_ended: return qvntuner::StreamEnd::source_ended;
    case StreamEnd::too_slow: return qvntuner::StreamEnd::too_slow;
    case StreamEnd::idle: return qvntuner::StreamEnd::idle;
    }
    return qvntuner::StreamEnd::source_ended;
}

qvntuner::RecordingLease ValueMapping::of(const application::RecordingLease& lease) const
{
    return qvntuner::RecordingLease{lease.id, lease.channel, lease.tuner};
}

} // namespace qvn::session
