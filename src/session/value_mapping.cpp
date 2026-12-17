#include "session/value_mapping.hpp"

#include "domain/contract.hpp"
#include "domain/event_vocabulary.hpp"
#include "session/error_mapping.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace qvn::session {

namespace {

/// @brief Maps a measure of a signal reading.
/// @param measure The measure, or nothing.
/// @param mapping The mapping of its unit.
/// @return The public measure, or nothing.
std::optional<qvntuner::SignalMeasure> measure_of(const std::optional<application::SignalMeasure>& measure, const ValueMapping& mapping)
{
    if (!measure) { return std::nullopt; }
    return qvntuner::SignalMeasure{measure->value, mapping.of(measure->unit)};
}

/// @brief Maps a stream of a service by the kind it announces, one overload for each kind.
class StreamVisitor final : public domain::ServiceComponentVisitor<qvntuner::Stream> {
public:
    /// @brief Makes the visitor.
    /// @param mapping The mapping of the enumerations a stream holds; it outlives the visitor.
    explicit StreamVisitor(const ValueMapping& mapping) noexcept : mapping_(mapping) {}

    /// @inheritdoc
    qvntuner::Stream visit(const domain::VideoComponent& component) override
    {
        return qvntuner::VideoStream{component.pid(), mapping_.of(component.codec())};
    }

    /// @inheritdoc
    qvntuner::Stream visit(const domain::AudioComponent& component) override
    {
        return qvntuner::AudioStream{component.pid(), mapping_.of(component.codec()), component.language().text(), mapping_.of(component.purpose())};
    }

    /// @inheritdoc
    qvntuner::Stream visit(const domain::SubtitleComponent& component) override
    {
        return qvntuner::SubtitleStream{component.pid(), component.language().text(), mapping_.of(component.style()), component.composition_page(),
            component.ancillary_page()};
    }

    /// @inheritdoc
    qvntuner::Stream visit(const domain::TeletextComponent& component) override
    {
        return qvntuner::TeletextStream{component.pid(), component.language().text(), mapping_.of(component.purpose()), component.page()};
    }

    /// @inheritdoc
    qvntuner::Stream visit(const domain::DataComponent& component) override
    {
        return qvntuner::DataStream{component.pid(), component.stream_type()};
    }

private:
    const ValueMapping& mapping_;
};

} // namespace

qvntuner::PlanInfo ValueMapping::of(const application::PlanSummary& summary, std::chrono::milliseconds lock_wait) const
{
    qvntuner::PlanInfo info{summary.name, summary.description.title, summary.description.countries, {}, summary.groups, summary.worst_case(lock_wait)};
    for (const auto delivery : summary.deliveries) { info.systems.emplace_back(application::display_name_of(delivery)); }
    return info;
}

qvntuner::Channel ValueMapping::of(const application::Channel& channel) const
{
    const auto& service = channel.numbered.service;
    return qvntuner::Channel{channel.numbered.number, service.name, service.original_network, service.transport_stream,
        service.service.value(), channel.carrier ? channel.carrier->frequency().hertz() : 0, of(service.details)};
}

qvntuner::Channel ValueMapping::of(const application::Channel& channel, const application::LogoCatalogue& logos) const
{
    auto mapped = of(channel);
    const auto& service = channel.numbered.service;
    if (const auto held = logos.info({service.original_network, service.transport_stream, service.service})) { mapped.logo = of(*held); }
    return mapped;
}

// The limits of the archive are the public ones.
static_assert(application::LogoKinds::most_bytes == qvntuner::max_logo_bytes);
static_assert(application::LogoCatalogue::most_logos == qvntuner::max_logos);

namespace {

/// @brief Maps the colour of a cell.
/// @param colour The colour.
/// @return The public colour.
qvntuner::TeletextColour colour_of(application::teletext::TeletextColour colour) noexcept
{
    using Internal = application::teletext::TeletextColour;
    switch (colour) {
    case Internal::black: return qvntuner::TeletextColour::black;
    case Internal::red: return qvntuner::TeletextColour::red;
    case Internal::green: return qvntuner::TeletextColour::green;
    case Internal::yellow: return qvntuner::TeletextColour::yellow;
    case Internal::blue: return qvntuner::TeletextColour::blue;
    case Internal::magenta: return qvntuner::TeletextColour::magenta;
    case Internal::cyan: return qvntuner::TeletextColour::cyan;
    case Internal::white: return qvntuner::TeletextColour::white;
    }
    std::unreachable();
}

/// @brief Maps how a cell is drawn.
/// @param cell The cell.
/// @return The flags, which are those of the `flags` member of the HTTP interface.
qvntuner::TeletextCellFlags flags_of(const application::teletext::TeletextCell& cell) noexcept
{
    using Flags = qvntuner::TeletextCellFlags;
    Flags flags = Flags::none;
    if (cell.flash) { flags = flags | Flags::flashing; }
    if (cell.boxed) { flags = flags | Flags::boxed; }
    if (cell.concealed) { flags = flags | Flags::concealed; }
    if (cell.mosaic) { flags = flags | Flags::mosaic; }
    if (cell.separated) { flags = flags | Flags::separated_mosaic; }
    switch (cell.size) {
    case application::teletext::CellSize::normal: break;
    case application::teletext::CellSize::double_height: flags = flags | Flags::double_height_upper; break;
    case application::teletext::CellSize::double_height_lower: flags = flags | Flags::double_height_lower; break;
    }
    return flags;
}

/// @brief Makes the address of a page that a cache holds.
/// @param magazine The magazine.
/// @param page The page number.
/// @return The address.
/// @exception std::bad_optional_access The magazine is not from 1 to 8, which no page of a cache has.
qvntuner::TeletextAddress address_of(std::uint8_t magazine, std::uint8_t page)
{
    return qvntuner::TeletextAddress::from_parts(magazine, page).value();
}

} // namespace

qvntuner::TeletextIndex ValueMapping::of(const std::vector<application::teletext::TeletextPageKey>& keys, std::uint64_t sequence) const
{
    qvntuner::TeletextIndex index{sequence, {}};
    for (const auto& key : keys) {
        const auto address = address_of(key.magazine, key.page);
        if (index.pages.empty() || !(index.pages.back().address == address)) { index.pages.push_back({address, {}}); }
        index.pages.back().subcodes.push_back(key.subcode);
    }
    return index;
}

qvntuner::TeletextPage ValueMapping::of(const application::teletext::TeletextPage& page) const
{
    const auto& header = page.header();
    qvntuner::TeletextPage mapped{address_of(header.magazine, header.page), header.subcode, page.pts(),
        {header.erase, header.newsflash, header.subtitle, header.suppress_header, header.update, header.interrupted, header.inhibit_display, header.serial},
        header.national_option, {}};
    for (std::size_t row = 0; row < application::teletext::TeletextPage::rows; ++row) {
        const auto cells = page.row(row);
        for (std::size_t column = 0; column < application::teletext::TeletextPage::columns; ++column) {
            const auto& cell = cells[column];
            mapped.cells[row][column] = {cell.character, cell.combining, colour_of(cell.foreground), colour_of(cell.background), flags_of(cell)};
        }
    }
    return mapped;
}

qvntuner::TeletextCueShown ValueMapping::of(const application::teletext::TeletextCue& cue) const
{
    return {cue.start_pts, cue.duration_ticks, cue.lines};
}

qvntuner::LogoFormat ValueMapping::of(application::LogoKind kind) const noexcept
{
    switch (kind) {
    case application::LogoKind::png: return qvntuner::LogoFormat::png;
    case application::LogoKind::jpeg: return qvntuner::LogoFormat::jpeg;
    case application::LogoKind::webp: return qvntuner::LogoFormat::webp;
    }
    std::unreachable();
}

qvntuner::LogoInfo ValueMapping::of(const application::LogoInfo& info) const { return {of(info.kind), info.size, info.version}; }

qvntuner::Logo ValueMapping::of(application::StoredLogo&& logo) const
{
    std::vector<std::uint8_t> bytes(logo.bytes.size());
    std::ranges::transform(logo.bytes, bytes.begin(), [](std::byte each) { return std::to_integer<std::uint8_t>(each); });
    return {of(logo.info), std::move(bytes)};
}

qvntuner::ServiceKind ValueMapping::of(domain::ServiceKind value) const noexcept
{
    using Internal = domain::ServiceKind;
    switch (value) {
    case Internal::television: return qvntuner::ServiceKind::television;
    case Internal::radio: return qvntuner::ServiceKind::radio;
    case Internal::data: return qvntuner::ServiceKind::data;
    case Internal::unclassified: return qvntuner::ServiceKind::unclassified;
    }
    std::unreachable();
}

qvntuner::VideoCodec ValueMapping::of(domain::VideoCodec value) const noexcept
{
    using Internal = domain::VideoCodec;
    switch (value) {
    case Internal::mpeg2: return qvntuner::VideoCodec::mpeg2;
    case Internal::h264: return qvntuner::VideoCodec::h264;
    case Internal::hevc: return qvntuner::VideoCodec::hevc;
    case Internal::vvc: return qvntuner::VideoCodec::vvc;
    case Internal::unrecognised: return qvntuner::VideoCodec::unrecognised;
    }
    std::unreachable();
}

qvntuner::AudioCodec ValueMapping::of(domain::AudioCodec value) const noexcept
{
    using Internal = domain::AudioCodec;
    switch (value) {
    case Internal::mpeg: return qvntuner::AudioCodec::mpeg;
    case Internal::aac: return qvntuner::AudioCodec::aac;
    case Internal::ac3: return qvntuner::AudioCodec::ac3;
    case Internal::eac3: return qvntuner::AudioCodec::eac3;
    case Internal::ac4: return qvntuner::AudioCodec::ac4;
    case Internal::dts: return qvntuner::AudioCodec::dts;
    case Internal::unrecognised: return qvntuner::AudioCodec::unrecognised;
    }
    std::unreachable();
}

qvntuner::AudioPurpose ValueMapping::of(domain::AudioPurpose value) const noexcept
{
    using Internal = domain::AudioPurpose;
    switch (value) {
    case Internal::unspecified: return qvntuner::AudioPurpose::unspecified;
    case Internal::clean_effects: return qvntuner::AudioPurpose::clean_effects;
    case Internal::hearing_impaired: return qvntuner::AudioPurpose::hearing_impaired;
    case Internal::visual_commentary: return qvntuner::AudioPurpose::visual_commentary;
    }
    std::unreachable();
}

qvntuner::SubtitleStyle ValueMapping::of(domain::SubtitleStyle value) const noexcept
{
    using Internal = domain::SubtitleStyle;
    switch (value) {
    case Internal::normal: return qvntuner::SubtitleStyle::normal;
    case Internal::hard_of_hearing: return qvntuner::SubtitleStyle::hard_of_hearing;
    }
    std::unreachable();
}

qvntuner::TeletextPurpose ValueMapping::of(domain::TeletextPurpose value) const noexcept
{
    using Internal = domain::TeletextPurpose;
    switch (value) {
    case Internal::initial: return qvntuner::TeletextPurpose::initial;
    case Internal::subtitles: return qvntuner::TeletextPurpose::subtitles;
    case Internal::information: return qvntuner::TeletextPurpose::information;
    case Internal::schedule: return qvntuner::TeletextPurpose::schedule;
    case Internal::hearing_impaired_subtitles: return qvntuner::TeletextPurpose::hearing_impaired_subtitles;
    }
    std::unreachable();
}

qvntuner::Stream ValueMapping::of(const domain::ServiceComponent& component) const
{
    StreamVisitor visitor(*this);
    return component.accept(visitor);
}

qvntuner::ServiceDetails ValueMapping::of(const domain::ServiceDetails& details) const
{
    qvntuner::ServiceDetails mapped{of(details.kind), details.service_type, details.provider, details.scrambled, details.high_definition, std::nullopt};
    if (details.components) {
        std::vector<qvntuner::Stream> streams;
        streams.reserve(details.components->size());
        for (const auto& component : *details.components) {
            QVN_EXPECTS(component != nullptr);
            streams.push_back(of(*component));
        }
        mapped.streams = std::move(streams);
    }
    return mapped;
}

application::ComponentPicks ValueMapping::of(const qvntuner::ComponentSelection& selection) const
{
    if (selection.is_all()) { return application::ComponentPicks{}; }
    const auto picks = application::ComponentPicks::parse(selection.text());
    QVN_EXPECTS(picks.has_value());
    return *picks;
}

qvntuner::GuideRefreshOutcome ValueMapping::of(application::GuideRefreshOutcome outcome) const noexcept
{
    using Internal = application::GuideRefreshOutcome;
    switch (outcome) {
    case Internal::none: return qvntuner::GuideRefreshOutcome::none;
    case Internal::completed: return qvntuner::GuideRefreshOutcome::completed;
    case Internal::interrupted: return qvntuner::GuideRefreshOutcome::interrupted;
    case Internal::failed: return qvntuner::GuideRefreshOutcome::failed;
    }
    std::unreachable();
}

qvntuner::GuideRefreshStatus ValueMapping::of(const application::GuideRefreshStatus& status) const
{
    qvntuner::GuideRefreshStatus mapped{status.running, status.total, status.visited, status.skipped, status.events, of(status.outcome), std::nullopt};
    if (status.start_refusal) { mapped.refusal = ErrorMapping().of(*status.start_refusal); }
    return mapped;
}

qvntuner::GuideEvent ValueMapping::of(const application::GuideEvent& event) const
{
    const domain::EventVocabulary words;
    qvntuner::GuideEvent mapped{event.event, event.starts, event.starts + event.lasts, event.title, event.description,
        event.details.extended_description, {}, {}};
    for (const auto genre : words.genres_of(event.details.content)) { mapped.genres.emplace_back(genre); }
    for (const auto& rating : words.ages_of(event.details.ratings)) {
        mapped.ratings.push_back({std::string(rating.country), static_cast<std::uint8_t>(rating.age)});
    }
    mapped.series_crid = event.details.series_crid;
    mapped.episode_crid = event.details.episode_crid;
    mapped.running_status = of(event.details.running_status);
    return mapped;
}

qvntuner::RunningStatus ValueMapping::of(domain::RunningStatus status) const noexcept
{
    using Internal = domain::RunningStatus;
    switch (status) {
    case Internal::undefined: return qvntuner::RunningStatus::undefined;
    case Internal::not_running: return qvntuner::RunningStatus::not_running;
    case Internal::starts_soon: return qvntuner::RunningStatus::starts_soon;
    case Internal::paused: return qvntuner::RunningStatus::paused;
    case Internal::running: return qvntuner::RunningStatus::running;
    case Internal::off_air: return qvntuner::RunningStatus::off_air;
    }
    std::unreachable();
}

qvntuner::ChannelGuide ValueMapping::of(const application::ChannelNow& answer) const
{
    qvntuner::ChannelGuide mapped{answer.channel.number, answer.channel.service.name, std::nullopt, std::nullopt};
    if (answer.now) { mapped.now = of(*answer.now); }
    if (answer.next) { mapped.next = of(*answer.next); }
    return mapped;
}

qvntuner::ClockComparison ValueMapping::of(const application::ClockReading& reading) const
{
    return qvntuner::ClockComparison{reading.skew, reading.observed, reading.suspect()};
}

qvntuner::LineupOrigin ValueMapping::of(application::LineupOrigin origin) const noexcept
{
    using application::LineupOrigin;
    switch (origin) {
    case LineupOrigin::empty: return qvntuner::LineupOrigin::empty;
    case LineupOrigin::restored: return qvntuner::LineupOrigin::restored;
    case LineupOrigin::scanned: return qvntuner::LineupOrigin::scanned;
    }
    std::unreachable();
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
    std::unreachable();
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
    mapped.origin = of(status.source.origin);
    mapped.plan = status.source.plan;
    return mapped;
}

qvntuner::ScanOrigin ValueMapping::of(application::ScanOrigin origin) const noexcept
{
    using application::ScanOrigin;
    switch (origin) {
    case ScanOrigin::none: return qvntuner::ScanOrigin::none;
    case ScanOrigin::configured_plan: return qvntuner::ScanOrigin::configured_plan;
    case ScanOrigin::named_plan: return qvntuner::ScanOrigin::named_plan;
    case ScanOrigin::chosen_carriers: return qvntuner::ScanOrigin::chosen_carriers;
    }
    std::unreachable();
}

qvntuner::SignalMeasure::Unit ValueMapping::of(application::SignalUnit unit) const noexcept
{
    using application::SignalUnit;
    switch (unit) {
    case SignalUnit::counter: return qvntuner::SignalMeasure::Unit::counter;
    case SignalUnit::percent: return qvntuner::SignalMeasure::Unit::percent;
    case SignalUnit::millidecibel: return qvntuner::SignalMeasure::Unit::millidecibel;
    }
    std::unreachable();
}

std::optional<qvntuner::SignalReading> ValueMapping::of(std::size_t tuner, const std::optional<application::SignalReading>& reading) const
{
    if (!reading) { return std::nullopt; }
    return qvntuner::SignalReading{tuner, reading->locked, measure_of(reading->strength, *this), measure_of(reading->noise_ratio, *this),
        measure_of(reading->quality, *this), reading->probe};
}

qvntuner::Device ValueMapping::of(const application::TunerDevice& device) const
{
    qvntuner::Device shown{device.name, device.detail, device.systems, device.vendor_id, device.product_id};
    shown.connection = of(device.link);
    return shown;
}

qvntuner::DeviceState ValueMapping::of(application::DeviceStatus status) const noexcept
{
    using Internal = application::DeviceStatus;
    switch (status) {
    case Internal::ready: return qvntuner::DeviceState::ready;
    case Internal::tuning: return qvntuner::DeviceState::tuning;
    case Internal::locked: return qvntuner::DeviceState::locked;
    case Internal::removed: return qvntuner::DeviceState::removed;
    case Internal::error: return qvntuner::DeviceState::error;
    }
    std::unreachable();
}

qvntuner::DeviceConnection ValueMapping::of(application::DeviceLink link) const noexcept
{
    using Internal = application::DeviceLink;
    switch (link) {
    case Internal::usb: return qvntuner::DeviceConnection::usb;
    case Internal::network: return qvntuner::DeviceConnection::network;
    case Internal::pcie: return qvntuner::DeviceConnection::pcie;
    case Internal::unknown: return qvntuner::DeviceConnection::unknown;
    }
    std::unreachable();
}

qvntuner::Device ValueMapping::of(const application::DeviceView& view) const
{
    auto shown = of(view.device);
    shown.state = of(view.status);
    return shown;
}

qvntuner::TunerUse ValueMapping::of(application::TunerUseKind use) const noexcept
{
    using Internal = application::TunerUseKind;
    switch (use) {
    case Internal::free: return qvntuner::TunerUse::free;
    case Internal::viewing: return qvntuner::TunerUse::viewing;
    case Internal::recording: return qvntuner::TunerUse::recording;
    case Internal::scanning: return qvntuner::TunerUse::scanning;
    case Internal::refreshing: return qvntuner::TunerUse::refreshing;
    case Internal::probing: return qvntuner::TunerUse::probing;
    }
    std::unreachable();
}

qvntuner::TunerOccupancy ValueMapping::of(const application::TunerUsage& usage) const
{
    qvntuner::TunerOccupancy shown{usage.index};
    shown.device = usage.device;
    shown.use = of(usage.use);
    shown.channel = usage.channel;
    shown.viewers = usage.viewers;
    shown.leases = usage.leases;
    shown.bytes = usage.counts.bytes;
    shown.continuity_errors = usage.counts.continuity_errors;
    shown.flagged_packets = usage.counts.flagged_packets;
    return shown;
}

qvntuner::PassportPlatform ValueMapping::of(application::PassportPlatform value) const noexcept
{
    using Internal = application::PassportPlatform;
    switch (value) {
    case Internal::windows: return qvntuner::PassportPlatform::windows;
    case Internal::linux_dvb: return qvntuner::PassportPlatform::linux_dvb;
    case Internal::macos: return qvntuner::PassportPlatform::macos;
    case Internal::network: return qvntuner::PassportPlatform::network;
    }
    std::unreachable();
}

qvntuner::DeliverySystem ValueMapping::of(application::DeliverySystem value) const noexcept
{
    using Internal = application::DeliverySystem;
    switch (value) {
    case Internal::dvb_s: return qvntuner::DeliverySystem::dvb_s;
    case Internal::dvb_s2: return qvntuner::DeliverySystem::dvb_s2;
    case Internal::dvb_s_turbo: return qvntuner::DeliverySystem::dvb_s_turbo;
    case Internal::dvb_t: return qvntuner::DeliverySystem::dvb_t;
    case Internal::dvb_t2: return qvntuner::DeliverySystem::dvb_t2;
    case Internal::dvb_c: return qvntuner::DeliverySystem::dvb_c;
    case Internal::dvb_c_annex_b: return qvntuner::DeliverySystem::dvb_c_annex_b;
    case Internal::dvb_c_annex_c: return qvntuner::DeliverySystem::dvb_c_annex_c;
    case Internal::dvb_c2: return qvntuner::DeliverySystem::dvb_c2;
    case Internal::dvb_h: return qvntuner::DeliverySystem::dvb_h;
    case Internal::isdb_s: return qvntuner::DeliverySystem::isdb_s;
    case Internal::isdb_t: return qvntuner::DeliverySystem::isdb_t;
    case Internal::isdb_c: return qvntuner::DeliverySystem::isdb_c;
    case Internal::atsc: return qvntuner::DeliverySystem::atsc;
    case Internal::atsc_mh: return qvntuner::DeliverySystem::atsc_mh;
    case Internal::dtmb: return qvntuner::DeliverySystem::dtmb;
    case Internal::cmmb: return qvntuner::DeliverySystem::cmmb;
    case Internal::dab: return qvntuner::DeliverySystem::dab;
    case Internal::dss: return qvntuner::DeliverySystem::dss;
    }
    std::unreachable();
}

qvntuner::Modulation ValueMapping::of(application::Modulation value) const noexcept
{
    using Internal = application::Modulation;
    switch (value) {
    case Internal::qpsk: return qvntuner::Modulation::qpsk;
    case Internal::qam_16: return qvntuner::Modulation::qam_16;
    case Internal::qam_32: return qvntuner::Modulation::qam_32;
    case Internal::qam_64: return qvntuner::Modulation::qam_64;
    case Internal::qam_128: return qvntuner::Modulation::qam_128;
    case Internal::qam_256: return qvntuner::Modulation::qam_256;
    case Internal::vsb_8: return qvntuner::Modulation::vsb_8;
    case Internal::vsb_16: return qvntuner::Modulation::vsb_16;
    case Internal::psk_8: return qvntuner::Modulation::psk_8;
    case Internal::apsk_16: return qvntuner::Modulation::apsk_16;
    case Internal::apsk_32: return qvntuner::Modulation::apsk_32;
    }
    std::unreachable();
}

qvntuner::MeasureKind ValueMapping::of(application::MeasureKind value) const noexcept
{
    using Internal = application::MeasureKind;
    switch (value) {
    case Internal::strength: return qvntuner::MeasureKind::strength;
    case Internal::quality: return qvntuner::MeasureKind::quality;
    case Internal::snr: return qvntuner::MeasureKind::snr;
    case Internal::ber: return qvntuner::MeasureKind::ber;
    }
    std::unreachable();
}

qvntuner::MeasureUnit ValueMapping::of(application::MeasureUnit value) const noexcept
{
    using Internal = application::MeasureUnit;
    switch (value) {
    case Internal::dbm: return qvntuner::MeasureUnit::dbm;
    case Internal::db: return qvntuner::MeasureUnit::db;
    case Internal::percent: return qvntuner::MeasureUnit::percent;
    case Internal::raw: return qvntuner::MeasureUnit::raw;
    case Internal::count: return qvntuner::MeasureUnit::count;
    }
    std::unreachable();
}

qvntuner::MeasureScale ValueMapping::of(application::MeasureScale value) const noexcept
{
    using Internal = application::MeasureScale;
    switch (value) {
    case Internal::calibrated: return qvntuner::MeasureScale::calibrated;
    case Internal::uncalibrated: return qvntuner::MeasureScale::uncalibrated;
    case Internal::unknown: return qvntuner::MeasureScale::unknown;
    }
    std::unreachable();
}

qvntuner::MeasureSource ValueMapping::of(application::MeasureSource value) const noexcept
{
    using Internal = application::MeasureSource;
    switch (value) {
    case Internal::bda_vendor: return qvntuner::MeasureSource::bda_vendor;
    case Internal::bda_standard: return qvntuner::MeasureSource::bda_standard;
    case Internal::linux_dtv_stat: return qvntuner::MeasureSource::linux_dtv_stat;
    case Internal::usb_socket: return qvntuner::MeasureSource::usb_socket;
    case Internal::sat_ip: return qvntuner::MeasureSource::sat_ip;
    }
    std::unreachable();
}

qvntuner::ProbeStepKind ValueMapping::of(application::ProbeStepKind value) const noexcept
{
    using Internal = application::ProbeStepKind;
    switch (value) {
    case Internal::open: return qvntuner::ProbeStepKind::open;
    case Internal::info: return qvntuner::ProbeStepKind::info;
    case Internal::delivery_systems: return qvntuner::ProbeStepKind::delivery_systems;
    case Internal::statistics: return qvntuner::ProbeStepKind::statistics;
    case Internal::topology: return qvntuner::ProbeStepKind::topology;
    case Internal::driver: return qvntuner::ProbeStepKind::driver;
    case Internal::vendor_registry: return qvntuner::ProbeStepKind::vendor_registry;
    case Internal::trial: return qvntuner::ProbeStepKind::trial;
    }
    std::unreachable();
}

qvntuner::ProbeResult ValueMapping::of(application::ProbeResult value) const noexcept
{
    using Internal = application::ProbeResult;
    switch (value) {
    case Internal::ok: return qvntuner::ProbeResult::ok;
    case Internal::unsupported: return qvntuner::ProbeResult::unsupported;
    case Internal::failed: return qvntuner::ProbeResult::failed;
    case Internal::skipped: return qvntuner::ProbeResult::skipped;
    }
    std::unreachable();
}

qvntuner::PassportNotice ValueMapping::of(application::PassportNotice value) const noexcept
{
    using Internal = application::PassportNotice;
    switch (value) {
    case Internal::bda_unknown: return qvntuner::PassportNotice::bda_unknown;
    case Internal::bda_uncalibrated: return qvntuner::PassportNotice::bda_uncalibrated;
    case Internal::bda_malformed_id: return qvntuner::PassportNotice::bda_malformed_id;
    case Internal::unknown_delivery_system: return qvntuner::PassportNotice::unknown_delivery_system;
    case Internal::statistics_not_reported: return qvntuner::PassportNotice::statistics_not_reported;
    case Internal::quirk_applied: return qvntuner::PassportNotice::quirk_applied;
    case Internal::statistic_scale_unknown: return qvntuner::PassportNotice::statistic_scale_unknown;
    }
    std::unreachable();
}

namespace {

/// @brief Maps a range of a passport.
/// @param range The range, or nothing.
/// @return The public range, or nothing.
std::optional<qvntuner::Range> range_of(const std::optional<application::ValueRange>& range)
{
    if (!range) { return std::nullopt; }
    return qvntuner::Range{range->min, range->max};
}

/// @brief Maps the failure a step of a probe ended with.
/// @param failure The failure, or nothing.
/// @return The public error, or nothing.
std::optional<qvntuner::Error> failure_of(const std::optional<application::TunerError>& failure)
{
    if (!failure) { return std::nullopt; }
    return ErrorMapping().of(*failure);
}

/// @brief Copies a text of a passport.
/// @param text The text, or nothing.
/// @return The text, or nothing.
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
    mapped.platform = of(passport.platform);
    mapped.ordinal = passport.device.ordinal;
    mapped.vendor_id = passport.device.vendor_id;
    mapped.product_id = passport.device.product_id;
    mapped.model = std::string(passport.device.model.view());
    mapped.driver_name = text_of(passport.device.driver.name);
    mapped.driver_version = text_of(passport.device.driver.version);
    for (const auto& system : passport.systems) {
        qvntuner::PassportSystem each;
        each.system = of(system.system);
        each.frequency_hz = range_of(system.frequency_hertz);
        each.symbol_rate = range_of(system.symbol_rate);
        each.bandwidths_hz = system.bandwidths_hertz;
        for (const auto modulation : system.modulations) { each.modulations.push_back(of(modulation)); }
        each.features = {system.features.multiple_plp, system.features.diseqc, system.features.fec_auto};
        mapped.systems.push_back(std::move(each));
    }
    for (const auto& measure : passport.measures) {
        mapped.measures.push_back({of(measure.kind), of(measure.unit), of(measure.scale), of(measure.source)});
    }
    mapped.tuner_group = passport.tuner_group;
    for (const auto& step : passport.steps) { mapped.steps.push_back({of(step.step), of(step.result), failure_of(step.code)}); }
    for (const auto notice : passport.notices) { mapped.notices.push_back(of(notice)); }
    if (passport.trial) {
        mapped.trial = qvntuner::PassportTrial{of(passport.trial->system), passport.trial->frequency_hertz, failure_of(passport.trial->failure),
            passport.trial->lock_millis};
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
    std::unreachable();
}

} // namespace qvn::session
