#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <optional>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "cabi/records.hpp"
#include "cabi/value_codes.hpp"

using qvn::cabi::Records;
using qvn::cabi::ValueCodes;
using namespace std::chrono_literals;

namespace {

/// @brief Makes a television channel with one stream of each kind.
/// @return The channel.
qvntuner::Channel television_channel()
{
    qvntuner::Channel channel{7, "Prova", 1, 2, 3, 546'000'000, {}};
    channel.details.kind = qvntuner::ServiceKind::television;
    channel.details.service_type = 0x19;
    channel.details.provider = "Rete";
    channel.details.scrambled = false;
    channel.details.high_definition = true;
    channel.details.streams = std::vector<qvntuner::Stream>{
        qvntuner::VideoStream{0x100, qvntuner::VideoCodec::h264},
        qvntuner::AudioStream{0x101, qvntuner::AudioCodec::eac3, "ita", qvntuner::AudioPurpose::hearing_impaired},
        qvntuner::SubtitleStream{0x102, "eng", qvntuner::SubtitleStyle::hard_of_hearing, 5, 6},
        qvntuner::TeletextStream{0x103, "fra", qvntuner::TeletextPurpose::subtitles, 0x777},
        qvntuner::DataStream{0x104, 0x0B}};
    return channel;
}

} // namespace

TEST_CASE("A channel keeps its identity and borrows its texts from the value it was made from", "[cabi][records]")
{
    const auto channel = television_channel();

    const auto record = Records().of(channel);

    CHECK(record.struct_size == sizeof(qvn_channel));
    CHECK(record.number == 7);
    CHECK(record.original_network == 1);
    CHECK(record.transport_stream == 2);
    CHECK(record.service == 3);
    CHECK(record.frequency_hz == 546'000'000);
    CHECK(record.kind == QVN_SERVICE_TELEVISION);
    CHECK(record.has_service_type == 1);
    CHECK(record.service_type == 0x19);
    CHECK(record.scrambled == QVN_TRI_NO);
    CHECK(record.high_definition == QVN_TRI_YES);
    CHECK(record.components_known == 1);
    CHECK(record.component_count == 5);
    CHECK(record.name == channel.name.c_str());
    CHECK(std::string(record.provider) == "Rete");
}

TEST_CASE("What the tables did not say stays unknown and is never a guess", "[cabi][records]")
{
    const qvntuner::Channel channel{9, "Nuda", 0, 0, 0, 0, {}};

    const auto record = Records().of(channel);

    CHECK(record.kind == QVN_SERVICE_UNCLASSIFIED);
    CHECK(record.has_service_type == 0);
    CHECK(record.service_type == 0);
    CHECK(record.scrambled == QVN_TRI_UNKNOWN);
    CHECK(record.high_definition == QVN_TRI_UNKNOWN);
    CHECK(record.components_known == 0);
    CHECK(record.component_count == 0);
    CHECK(std::string(record.provider).empty());
    CHECK(Records().components_of(channel).empty());
}

TEST_CASE("A programme map that lists no stream is known and empty", "[cabi][records]")
{
    qvntuner::Channel channel{9, "Vuota", 0, 0, 0, 0, {}};
    channel.details.streams = std::vector<qvntuner::Stream>{};

    const auto record = Records().of(channel);

    CHECK(record.components_known == 1);
    CHECK(record.component_count == 0);
}

TEST_CASE("Each kind of stream gives the fields of its kind and an empty language where it has none", "[cabi][records]")
{
    const auto channel = television_channel();

    const auto components = Records().components_of(channel);

    REQUIRE(components.size() == 5);
    CHECK(components[0].kind == QVN_COMPONENT_VIDEO);
    CHECK(components[0].pid == 0x100);
    CHECK(components[0].codec == QVN_VIDEO_H264);
    CHECK(std::string(components[0].language).empty());
    CHECK(components[1].kind == QVN_COMPONENT_AUDIO);
    CHECK(components[1].codec == QVN_AUDIO_EAC3);
    CHECK(components[1].purpose == QVN_AUDIO_PURPOSE_HEARING_IMPAIRED);
    CHECK(std::string(components[1].language) == "ita");
    CHECK(components[2].kind == QVN_COMPONENT_SUBTITLE);
    CHECK(components[2].purpose == QVN_SUBTITLE_HARD_OF_HEARING);
    CHECK(components[2].page == 5);
    CHECK(components[2].ancillary_page == 6);
    CHECK(std::string(components[2].language) == "eng");
    CHECK(components[3].kind == QVN_COMPONENT_TELETEXT);
    CHECK(components[3].purpose == QVN_TELETEXT_SUBTITLES);
    CHECK(components[3].page == 0x777);
    CHECK(std::string(components[3].language) == "fra");
    CHECK(components[4].kind == QVN_COMPONENT_DATA);
    CHECK(components[4].stream_type == 0x0B);
    for (const auto& component : components) { CHECK(component.struct_size == sizeof(qvn_component)); }
}

TEST_CASE("Every value of the enumerations has its constant", "[cabi][records][codes]")
{
    using namespace qvntuner;
    const ValueCodes codes;
    CHECK(codes.of(ServiceKind::television) == QVN_SERVICE_TELEVISION);
    CHECK(codes.of(ServiceKind::radio) == QVN_SERVICE_RADIO);
    CHECK(codes.of(ServiceKind::data) == QVN_SERVICE_DATA);
    CHECK(codes.of(ServiceKind::unclassified) == QVN_SERVICE_UNCLASSIFIED);
    CHECK(codes.of(VideoCodec::mpeg2) == QVN_VIDEO_MPEG2);
    CHECK(codes.of(VideoCodec::h264) == QVN_VIDEO_H264);
    CHECK(codes.of(VideoCodec::hevc) == QVN_VIDEO_HEVC);
    CHECK(codes.of(VideoCodec::vvc) == QVN_VIDEO_VVC);
    CHECK(codes.of(VideoCodec::unrecognised) == QVN_VIDEO_UNRECOGNISED);
    CHECK(codes.of(AudioCodec::mpeg) == QVN_AUDIO_MPEG);
    CHECK(codes.of(AudioCodec::aac) == QVN_AUDIO_AAC);
    CHECK(codes.of(AudioCodec::ac3) == QVN_AUDIO_AC3);
    CHECK(codes.of(AudioCodec::eac3) == QVN_AUDIO_EAC3);
    CHECK(codes.of(AudioCodec::ac4) == QVN_AUDIO_AC4);
    CHECK(codes.of(AudioCodec::dts) == QVN_AUDIO_DTS);
    CHECK(codes.of(AudioCodec::unrecognised) == QVN_AUDIO_UNRECOGNISED);
    CHECK(codes.of(AudioPurpose::unspecified) == QVN_AUDIO_PURPOSE_UNSPECIFIED);
    CHECK(codes.of(AudioPurpose::clean_effects) == QVN_AUDIO_PURPOSE_CLEAN_EFFECTS);
    CHECK(codes.of(AudioPurpose::hearing_impaired) == QVN_AUDIO_PURPOSE_HEARING_IMPAIRED);
    CHECK(codes.of(AudioPurpose::visual_commentary) == QVN_AUDIO_PURPOSE_VISUAL_COMMENTARY);
    CHECK(codes.of(SubtitleStyle::normal) == QVN_SUBTITLE_NORMAL);
    CHECK(codes.of(SubtitleStyle::hard_of_hearing) == QVN_SUBTITLE_HARD_OF_HEARING);
    CHECK(codes.of(TeletextPurpose::initial) == QVN_TELETEXT_INITIAL);
    CHECK(codes.of(TeletextPurpose::subtitles) == QVN_TELETEXT_SUBTITLES);
    CHECK(codes.of(TeletextPurpose::information) == QVN_TELETEXT_INFORMATION);
    CHECK(codes.of(TeletextPurpose::schedule) == QVN_TELETEXT_SCHEDULE);
    CHECK(codes.of(TeletextPurpose::hearing_impaired_subtitles) == QVN_TELETEXT_HEARING_IMPAIRED_SUBTITLES);
    CHECK(codes.of(LineupOrigin::empty) == QVN_LINEUP_EMPTY);
    CHECK(codes.of(LineupOrigin::restored) == QVN_LINEUP_RESTORED);
    CHECK(codes.of(LineupOrigin::scanned) == QVN_LINEUP_SCANNED);
    CHECK(codes.of(ScanOutcome::none) == QVN_SCAN_NONE);
    CHECK(codes.of(ScanOutcome::completed) == QVN_SCAN_COMPLETED);
    CHECK(codes.of(ScanOutcome::interrupted) == QVN_SCAN_INTERRUPTED);
    CHECK(codes.of(ScanOutcome::nothing_found) == QVN_SCAN_NOTHING_FOUND);
    CHECK(codes.of(GuideRefreshOutcome::none) == QVN_REFRESH_NONE);
    CHECK(codes.of(GuideRefreshOutcome::completed) == QVN_REFRESH_COMPLETED);
    CHECK(codes.of(GuideRefreshOutcome::interrupted) == QVN_REFRESH_INTERRUPTED);
    CHECK(codes.of(GuideRefreshOutcome::failed) == QVN_REFRESH_FAILED);
    CHECK(codes.of(SignalMeasure::Unit::counter) == QVN_UNIT_COUNTER);
    CHECK(codes.of(SignalMeasure::Unit::percent) == QVN_UNIT_PERCENT);
    CHECK(codes.of(SignalMeasure::Unit::millidecibel) == QVN_UNIT_MILLIDECIBEL);
    CHECK(codes.of(StreamEnd::idle) == QVN_STREAM_IDLE);
    CHECK(codes.of(StreamEnd::too_slow) == QVN_STREAM_TOO_SLOW);
    CHECK(codes.of(StreamEnd::source_ended) == QVN_STREAM_SOURCE_ENDED);
}

TEST_CASE("The state of a scan keeps its counters and counts its bands and its preview", "[cabi][records]")
{
    qvntuner::ScanStatus status;
    status.running = true;
    status.asked = 3;
    status.total = 9;
    status.services = 4;
    status.outcome = qvntuner::ScanOutcome::interrupted;
    status.resumed_from = 2;
    status.band = {{546'000'000, 4}, {562'000'000, std::nullopt}};
    status.preview = {"Uno", "Due", "Tre"};
    status.generation = 12;

    const auto record = Records().of(status);
    const auto asked = Records().of(status.band[0]);
    const auto waiting = Records().of(status.band[1]);

    CHECK(record.running == 1);
    CHECK(record.outcome == QVN_SCAN_INTERRUPTED);
    CHECK(record.has_resumed_from == 1);
    CHECK(record.resumed_from == 2);
    CHECK(record.band_count == 2);
    CHECK(record.preview_count == 3);
    CHECK((record.asked == 3 && record.total == 9 && record.services == 4 && record.generation == 12));
    CHECK(asked.has_services == 1);
    CHECK(asked.services == 4);
    CHECK(asked.frequency_hz == 546'000'000);
    CHECK(waiting.has_services == 0);
    CHECK(waiting.services == 0);
}

TEST_CASE("An event of the guide gives its times in seconds and counts its genres and ratings", "[cabi][records]")
{
    qvntuner::GuideEvent event;
    event.event = 77;
    event.start = std::chrono::sys_seconds(std::chrono::seconds(1'000));
    event.stop = std::chrono::sys_seconds(std::chrono::seconds(4'600));
    event.title = "Titolo";
    event.description = "Breve";
    event.extended_description = "Lunga";
    event.genres = {"Movie/Drama", "News"};
    event.ratings = {{"ITA", 14}};
    qvntuner::ChannelGuide entry{5, "Cinque", event, std::nullopt};

    const auto record = Records().of(event);
    const auto channel = Records().of(entry);
    const auto rating = Records().of(event.ratings[0]);

    CHECK(record.event == 77);
    CHECK(record.start == 1'000);
    CHECK(record.stop == 4'600);
    CHECK(record.genre_count == 2);
    CHECK(record.rating_count == 1);
    CHECK(std::string(record.title) == "Titolo");
    CHECK(std::string(record.description) == "Breve");
    CHECK(std::string(record.extended_description) == "Lunga");
    CHECK(channel.number == 5);
    CHECK(channel.has_now == 1);
    CHECK(channel.has_next == 0);
    CHECK(std::string(channel.name) == "Cinque");
    CHECK(rating.age == 14);
    CHECK(std::string(rating.country) == "ITA");
}

TEST_CASE("The comparison of the clocks is empty until a time table was read", "[cabi][records]")
{
    const auto none = Records().of(std::optional<qvntuner::ClockComparison>{});
    const auto read = Records().of(std::optional<qvntuner::ClockComparison>{qvntuner::ClockComparison{-130s, std::chrono::sys_seconds(500s), true}});

    CHECK(none.available == 0);
    CHECK(none.skew_seconds == 0);
    CHECK(read.available == 1);
    CHECK(read.suspect == 1);
    CHECK(read.skew_seconds == -130);
    CHECK(read.observed == 500);
}

TEST_CASE("A refresh of the guide that could not run carries the status of its refusal", "[cabi][records]")
{
    qvntuner::GuideRefreshStatus status;
    status.running = false;
    status.total = 8;
    status.visited = 5;
    status.skipped = 2;
    status.events = 640;
    status.outcome = qvntuner::GuideRefreshOutcome::failed;
    status.refusal = qvntuner::Error::guide_refresh_empty_lineup;

    const auto record = Records().of(status);
    const qvntuner::GuideRefreshStatus none;
    const auto clean = Records().of(none);

    CHECK(record.outcome == QVN_REFRESH_FAILED);
    CHECK(record.has_refusal == 1);
    CHECK(record.refusal == QVN_STATUS_GUIDE_REFRESH_EMPTY_LINEUP);
    CHECK((record.total == 8 && record.visited == 5 && record.skipped == 2 && record.events == 640));
    CHECK(clean.has_refusal == 0);
    CHECK(clean.refusal == QVN_STATUS_OK);
}

TEST_CASE("A tuner that is not open has no reading, and one that is gives each measure with its unit", "[cabi][records]")
{
    const qvntuner::SignalReading reading{1, true, qvntuner::SignalMeasure{-52'000, qvntuner::SignalMeasure::Unit::millidecibel}, std::nullopt,
        qvntuner::SignalMeasure{88, qvntuner::SignalMeasure::Unit::percent}};

    const auto absent = Records().of(0, std::nullopt);
    const auto present = Records().of(1, reading);

    CHECK(absent.available == 0);
    CHECK(absent.tuner == 0);
    CHECK(present.available == 1);
    CHECK(present.tuner == 1);
    CHECK(present.locked == 1);
    CHECK(present.has_strength == 1);
    CHECK(present.strength == -52'000);
    CHECK(present.strength_unit == QVN_UNIT_MILLIDECIBEL);
    CHECK(present.has_noise_ratio == 0);
    CHECK(present.has_quality == 1);
    CHECK(present.quality == 88);
    CHECK(present.quality_unit == QVN_UNIT_PERCENT);
}

TEST_CASE("A plan keeps its counts, clamps a count that does not fit and borrows its names", "[cabi][records][plans]")
{
    const qvntuner::PlanInfo plan{"europe", "Europe, DVB-T and DVB-T2", {"DE", "FR", "IT"}, {"DVB-T", "DVB-T2"}, 120, std::chrono::seconds(7200)};
    const auto record = Records().of(plan);
    CHECK(record.struct_size == sizeof(qvn_plan_info));
    CHECK(record.carriers == 120);
    CHECK(record.country_count == 3);
    CHECK(record.system_count == 2);
    CHECK(record.estimated_seconds == 7200);
    CHECK(std::strcmp(record.name, "europe") == 0);
    CHECK(record.name == plan.name.c_str());
    CHECK(std::strcmp(record.title, "Europe, DVB-T and DVB-T2") == 0);

    const qvntuner::PlanInfo none{"x", "X", {}, {}, std::numeric_limits<std::size_t>::max(), std::chrono::seconds(0)};
    const auto clamped = Records().of(none);
    CHECK(clamped.carriers == std::numeric_limits<std::uint32_t>::max());
    CHECK(clamped.country_count == 0);
    CHECK(clamped.system_count == 0);
    CHECK(clamped.estimated_seconds == 0);
}

// GCC 16 wrongly reads this copied version as uninitialized.
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmaybe-uninitialized"
#endif
TEST_CASE("A logo gives its format, its media type and the bytes it borrows", "[cabi][records][logo]")
{
    const std::array<qvntuner::LogoFormat, 3> formats{qvntuner::LogoFormat::png, qvntuner::LogoFormat::jpeg, qvntuner::LogoFormat::webp};
    const std::array<std::uint32_t, 3> codes{QVN_LOGO_PNG, QVN_LOGO_JPEG, QVN_LOGO_WEBP};
    const std::array<const char*, 3> types{"image/png", "image/jpeg", "image/webp"};
    for (std::size_t each = 0; each < formats.size(); ++each) {
        const qvntuner::Logo logo{{formats[each], 3, "0123456789abcdef0123456789abcdef"}, {1, 2, 3}};
        const auto record = Records().of(logo);
        INFO(each);
        CHECK(record.struct_size == sizeof(qvn_logo_info));
        CHECK(record.format == codes[each]);
        CHECK(record.size == 3);
        CHECK(std::strcmp(record.content_type, types[each]) == 0);
        CHECK(std::strcmp(record.version, "0123456789abcdef0123456789abcdef") == 0);
        CHECK(record.bytes == logo.bytes.data());
    }
}
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic pop
#endif

TEST_CASE("A device says which of its identifiers it knows, and a tuner which of its places", "[cabi][records][devices]")
{
    qvntuner::Device usb;
    usb.name = "Stick";
    usb.detail = "bus 2";
    usb.systems = {"DVB-T", "DVB-T2", "DVB-C"};
    usb.vendor_id = 0x2013;
    usb.product_id = 0;
    usb.state = qvntuner::DeviceState::locked;
    usb.connection = qvntuner::DeviceConnection::usb;
    const auto known = Records().of(usb);
    CHECK(known.has_vendor_id == 1);
    CHECK(known.vendor_id == 0x2013);
    CHECK(known.has_product_id == 1);
    CHECK(known.product_id == 0);
    CHECK(known.system_count == 3);
    CHECK(known.state == QVN_DEVICE_LOCKED);
    CHECK(known.connection == QVN_CONNECTION_USB);
    CHECK(std::strcmp(known.detail, "bus 2") == 0);

    const qvntuner::Device unnamed;
    const auto blank = Records().of(unnamed);
    CHECK(blank.has_vendor_id == 0);
    CHECK(blank.has_product_id == 0);
    CHECK(blank.system_count == 0);
    CHECK(blank.connection == QVN_CONNECTION_UNKNOWN);
    CHECK(std::strcmp(blank.name, "") == 0);

    qvntuner::TunerOccupancy occupancy;
    occupancy.index = 1;
    occupancy.use = qvntuner::TunerUse::recording;
    occupancy.device = 0;
    occupancy.channel = 0;
    occupancy.viewers = 2;
    occupancy.leases = 1;
    occupancy.bytes = std::numeric_limits<std::uint64_t>::max();
    occupancy.continuity_errors = 9;
    occupancy.flagged_packets = 4;
    const auto held = Records().of(occupancy);
    CHECK(held.has_device == 1);
    CHECK(held.device == 0);
    CHECK(held.has_channel == 1);
    CHECK(held.channel == 0);
    CHECK(held.use == QVN_TUNER_RECORDING);
    CHECK(held.index == 1);
    CHECK(held.viewers == 2);
    CHECK(held.leases == 1);
    CHECK(held.bytes == std::numeric_limits<std::uint64_t>::max());
    CHECK(held.continuity_errors == 9);
    CHECK(held.flagged_packets == 4);
    CHECK(held.reserved == 0);

    const qvntuner::TunerOccupancy idle;
    const auto free = Records().of(idle);
    CHECK(free.has_device == 0);
    CHECK(free.has_channel == 0);
    CHECK(free.use == QVN_TUNER_FREE);
}

TEST_CASE("A lease and a carrier group of a scan keep what they were given", "[cabi][records][leases]")
{
    const qvntuner::RecordingLeaseInfo lease{"lease-7", 12, 3};
    const auto record = Records().of(lease);
    CHECK(record.struct_size == sizeof(qvn_lease_info));
    CHECK(record.channel == 12);
    CHECK(record.tuner == 3);
    CHECK(record.id == lease.id.c_str());

    const auto asked = Records().of(qvntuner::ScanBand{474'000'000, 0});
    CHECK(asked.has_services == 1);
    CHECK(asked.services == 0);
    CHECK(asked.frequency_hz == 474'000'000);
    const auto waiting = Records().of(qvntuner::ScanBand{482'000'000, std::nullopt});
    CHECK(waiting.has_services == 0);
    CHECK(waiting.services == 0);
    CHECK(waiting.frequency_hz == 482'000'000);
}