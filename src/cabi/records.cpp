#include "cabi/records.hpp"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <variant>

#include "cabi/statuses.hpp"
#include "cabi/value_codes.hpp"

namespace qvn::cabi {

namespace {

/// @brief Writes a boolean as the flag of a record.
/// @param value The boolean.
/// @return 1 or 0.
std::uint32_t flag(bool value) noexcept
{
    return value ? 1U : 0U;
}

/// @brief Writes a size as the count of a record, which holds 32 bits.
/// @param size The size.
/// @return The size, or the largest count when it does not fit.
std::uint32_t count_of(std::size_t size) noexcept
{
    return static_cast<std::uint32_t>((std::min)(size, static_cast<std::size_t>((std::numeric_limits<std::uint32_t>::max)())));
}

/// @brief Writes a fact that may be unknown.
/// @param fact The fact.
/// @return `QVN_TRI_UNKNOWN`, `QVN_TRI_YES` or `QVN_TRI_NO`.
std::uint32_t tri_of(const std::optional<bool>& fact) noexcept
{
    if (!fact.has_value()) { return QVN_TRI_UNKNOWN; }
    return *fact ? QVN_TRI_YES : QVN_TRI_NO;
}

/// @brief Makes the record of a component with the fields every kind has.
/// @param kind The kind.
/// @param pid The packet identifier.
/// @return The record, with an empty language.
qvn_component blank(std::uint32_t kind, std::uint32_t pid) noexcept
{
    qvn_component record{};
    record.struct_size = sizeof(qvn_component);
    record.kind = kind;
    record.pid = pid;
    record.language = "";
    return record;
}

/// @brief Maps each alternative of a stream to the record of its kind.
class ComponentVisitor final {
public:
    /// @brief Maps a video stream.
    /// @param stream The stream.
    /// @return The record.
    qvn_component operator()(const qvntuner::VideoStream& stream) const
    {
        auto record = blank(QVN_COMPONENT_VIDEO, stream.pid);
        record.codec = ValueCodes().of(stream.codec);
        return record;
    }

    /// @brief Maps an audio stream.
    /// @param stream The stream.
    /// @return The record.
    qvn_component operator()(const qvntuner::AudioStream& stream) const
    {
        auto record = blank(QVN_COMPONENT_AUDIO, stream.pid);
        record.codec = ValueCodes().of(stream.codec);
        record.purpose = ValueCodes().of(stream.purpose);
        record.language = stream.language.c_str();
        return record;
    }

    /// @brief Maps a subtitle stream.
    /// @param stream The stream.
    /// @return The record.
    qvn_component operator()(const qvntuner::SubtitleStream& stream) const
    {
        auto record = blank(QVN_COMPONENT_SUBTITLE, stream.pid);
        record.purpose = ValueCodes().of(stream.style);
        record.page = stream.composition_page;
        record.ancillary_page = stream.ancillary_page;
        record.language = stream.language.c_str();
        return record;
    }

    /// @brief Maps a teletext stream.
    /// @param stream The stream.
    /// @return The record.
    qvn_component operator()(const qvntuner::TeletextStream& stream) const
    {
        auto record = blank(QVN_COMPONENT_TELETEXT, stream.pid);
        record.purpose = ValueCodes().of(stream.purpose);
        record.page = stream.page;
        record.language = stream.language.c_str();
        return record;
    }

    /// @brief Maps a data stream.
    /// @param stream The stream.
    /// @return The record.
    qvn_component operator()(const qvntuner::DataStream& stream) const
    {
        auto record = blank(QVN_COMPONENT_DATA, stream.pid);
        record.stream_type = stream.stream_type;
        return record;
    }
};

} // namespace

qvn_channel Records::of(const qvntuner::Channel& channel) const
{
    const auto& details = channel.details;
    qvn_channel record{};
    record.struct_size = sizeof(qvn_channel);
    record.number = channel.number;
    record.original_network = channel.original_network;
    record.transport_stream = channel.transport_stream;
    record.service = channel.service;
    record.kind = ValueCodes().of(details.kind);
    record.has_service_type = flag(details.service_type.has_value());
    record.service_type = details.service_type.value_or(0);
    record.scrambled = tri_of(details.scrambled);
    record.high_definition = tri_of(details.high_definition);
    record.components_known = flag(details.streams.has_value());
    record.component_count = details.streams ? count_of(details.streams->size()) : 0U;
    record.frequency_hz = channel.frequency_hz;
    record.name = channel.name.c_str();
    record.provider = details.provider.c_str();
    record.has_logo = flag(channel.logo.has_value());
    if (channel.logo) {
        record.logo_format = ValueCodes().of(channel.logo->format);
        record.logo_size = channel.logo->size;
        record.logo_version = channel.logo->version.c_str();
    } else {
        record.logo_version = "";
    }
    return record;
}

qvn_logo_info Records::of(const qvntuner::Logo& logo) const
{
    qvn_logo_info record{};
    record.struct_size = sizeof(qvn_logo_info);
    record.format = ValueCodes().of(logo.info.format);
    record.size = logo.info.size;
    record.content_type = qvntuner::content_type_of(logo.info.format).data();
    record.version = logo.info.version.c_str();
    record.bytes = logo.bytes.data();
    return record;
}

qvn_component Records::of(const qvntuner::Stream& stream) const
{
    return std::visit(ComponentVisitor(), stream);
}

std::vector<qvn_component> Records::components_of(const qvntuner::Channel& channel) const
{
    std::vector<qvn_component> records;
    if (!channel.details.streams) { return records; }
    records.reserve(channel.details.streams->size());
    for (const auto& stream : *channel.details.streams) { records.push_back(of(stream)); }
    return records;
}

qvn_scan_status Records::of(const qvntuner::ScanStatus& status) const
{
    qvn_scan_status record{};
    record.struct_size = sizeof(qvn_scan_status);
    record.running = flag(status.running);
    record.outcome = ValueCodes().of(status.outcome);
    record.has_resumed_from = flag(status.resumed_from.has_value());
    record.band_count = count_of(status.band.size());
    record.preview_count = count_of(status.preview.size());
    record.asked = status.asked;
    record.total = status.total;
    record.services = status.services;
    record.resumed_from = status.resumed_from.value_or(0);
    record.generation = status.generation;
    record.origin = ValueCodes().of(status.origin);
    record.plan = status.plan.c_str();
    return record;
}

qvn_plan_info Records::of(const qvntuner::PlanInfo& plan) const
{
    qvn_plan_info record{};
    record.struct_size = sizeof(qvn_plan_info);
    record.carriers = count_of(plan.carriers);
    record.country_count = count_of(plan.countries.size());
    record.system_count = count_of(plan.systems.size());
    record.estimated_seconds = static_cast<uint64_t>(plan.estimated.count());
    record.name = plan.name.c_str();
    record.title = plan.title.c_str();
    return record;
}

qvn_scan_band Records::of(const qvntuner::ScanBand& band) const
{
    qvn_scan_band record{};
    record.struct_size = sizeof(qvn_scan_band);
    record.has_services = flag(band.services.has_value());
    record.frequency_hz = band.frequency_hz;
    record.services = band.services.value_or(0);
    return record;
}

qvn_channel_guide Records::of(const qvntuner::ChannelGuide& entry) const
{
    qvn_channel_guide record{};
    record.struct_size = sizeof(qvn_channel_guide);
    record.number = entry.number;
    record.has_now = flag(entry.now.has_value());
    record.has_next = flag(entry.next.has_value());
    record.name = entry.name.c_str();
    return record;
}

qvn_guide_event Records::of(const qvntuner::GuideEvent& event) const
{
    qvn_guide_event record{};
    record.struct_size = sizeof(qvn_guide_event);
    record.event = event.event;
    record.genre_count = count_of(event.genres.size());
    record.rating_count = count_of(event.ratings.size());
    record.start = event.start.time_since_epoch().count();
    record.stop = event.stop.time_since_epoch().count();
    record.title = event.title.c_str();
    record.description = event.description.c_str();
    record.extended_description = event.extended_description.c_str();
    record.running_status = ValueCodes().of(event.running_status);
    record.series_crid = event.series_crid.c_str();
    record.episode_crid = event.episode_crid.c_str();
    return record;
}

qvn_guide_rating Records::of(const qvntuner::GuideRating& rating) const
{
    qvn_guide_rating record{};
    record.struct_size = sizeof(qvn_guide_rating);
    record.age = rating.age;
    record.country = rating.country.c_str();
    return record;
}

qvn_clock_comparison Records::of(const std::optional<qvntuner::ClockComparison>& comparison) const
{
    qvn_clock_comparison record{};
    record.struct_size = sizeof(qvn_clock_comparison);
    if (!comparison) { return record; }
    record.available = 1;
    record.suspect = flag(comparison->suspect);
    record.skew_seconds = comparison->skew.count();
    record.observed = comparison->observed.time_since_epoch().count();
    return record;
}

qvn_guide_refresh_status Records::of(const qvntuner::GuideRefreshStatus& status) const
{
    qvn_guide_refresh_status record{};
    record.struct_size = sizeof(qvn_guide_refresh_status);
    record.running = flag(status.running);
    record.outcome = ValueCodes().of(status.outcome);
    record.has_refusal = flag(status.refusal.has_value());
    record.refusal = status.refusal ? Statuses().of(*status.refusal) : QVN_STATUS_OK;
    record.total = status.total;
    record.visited = status.visited;
    record.skipped = status.skipped;
    record.events = status.events;
    return record;
}

qvn_signal_reading Records::of(std::size_t tuner, const std::optional<qvntuner::SignalReading>& reading) const
{
    qvn_signal_reading record{};
    record.struct_size = sizeof(qvn_signal_reading);
    record.tuner = count_of(tuner);
    if (!reading) { return record; }
    record.available = 1;
    record.probe = flag(reading->probe);
    record.locked = flag(reading->locked);
    if (reading->strength) {
        record.has_strength = 1;
        record.strength_unit = ValueCodes().of(reading->strength->unit);
        record.strength = reading->strength->value;
    }
    if (reading->noise_ratio) {
        record.has_noise_ratio = 1;
        record.noise_ratio_unit = ValueCodes().of(reading->noise_ratio->unit);
        record.noise_ratio = reading->noise_ratio->value;
    }
    if (reading->quality) {
        record.has_quality = 1;
        record.quality_unit = ValueCodes().of(reading->quality->unit);
        record.quality = reading->quality->value;
    }
    return record;
}

qvn_device Records::of(const qvntuner::Device& device) const
{
    qvn_device record{};
    record.struct_size = sizeof(qvn_device);
    record.state = ValueCodes().of(device.state);
    record.connection = ValueCodes().of(device.connection);
    record.has_vendor_id = flag(device.vendor_id.has_value());
    record.vendor_id = device.vendor_id.value_or(0);
    record.has_product_id = flag(device.product_id.has_value());
    record.product_id = device.product_id.value_or(0);
    record.system_count = count_of(device.systems.size());
    record.name = device.name.c_str();
    record.detail = device.detail.c_str();
    return record;
}

qvn_tuner Records::of(const qvntuner::TunerOccupancy& occupancy) const
{
    qvn_tuner record{};
    record.struct_size = sizeof(qvn_tuner);
    record.use = ValueCodes().of(occupancy.use);
    record.has_device = flag(occupancy.device.has_value());
    record.has_channel = flag(occupancy.channel.has_value());
    record.channel = occupancy.channel.value_or(0);
    record.index = occupancy.index;
    record.device = occupancy.device.value_or(0);
    record.viewers = occupancy.viewers;
    record.leases = occupancy.leases;
    record.bytes = occupancy.bytes;
    record.continuity_errors = occupancy.continuity_errors;
    record.flagged_packets = occupancy.flagged_packets;
    return record;
}

qvn_lease_info Records::of(const qvntuner::RecordingLeaseInfo& lease) const
{
    qvn_lease_info record{};
    record.struct_size = sizeof(qvn_lease_info);
    record.channel = lease.channel;
    record.tuner = lease.tuner;
    record.id = lease.id.c_str();
    return record;
}

qvn_lease_info Records::of(const qvntuner::RecordingLease& lease) const
{
    qvn_lease_info record{};
    record.struct_size = sizeof(qvn_lease_info);
    record.channel = lease.channel();
    record.tuner = lease.tuner();
    record.id = lease.id().c_str();
    return record;
}

qvn_health Records::of(const qvntuner::Health& health) const
{
    qvn_health record{};
    record.struct_size = sizeof(qvn_health);
    record.lineup = ValueCodes().of(health.lineup);
    record.has_scan_refusal = flag(health.scan_refusal.has_value());
    record.scan_refusal = health.scan_refusal ? Statuses().of(*health.scan_refusal) : QVN_STATUS_OK;
    record.log_failures = health.log_failures;
    return record;
}

} // namespace qvn::cabi