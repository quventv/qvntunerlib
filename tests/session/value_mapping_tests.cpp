#include <array>
#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "application/guide_now.hpp"
#include "application/logo_archive.hpp"
#include "application/silent_diagnostics.hpp"
#include "application/multiplex_key.hpp"
#include "../support/discard.hpp"
#include "../support/precondition_trap.hpp"
#include "../support/present.hpp"
#include "device_passport_fixtures.hpp"
#include "domain/multiplex.hpp"
#include "domain/service_vocabulary.hpp"
#include "session/value_mapping.hpp"

using namespace qvn;
using session::ValueMapping;

namespace {

/// @brief Makes the channel of a service with a name; the name is moved in, never copied from a literal inside the aggregate.
application::Channel channel_named(std::string name)
{
    application::ScannedService service{0x20FA, 0x0102, domain::ServiceId(0x1F40), std::nullopt, std::move(name)};
    return application::Channel{application::NumberedService{std::move(service), 7},
        std::make_shared<domain::TerrestrialMultiplex>(*domain::Frequency::from_hertz(546'000'000), 8'000'000, std::nullopt)};
}

} // namespace

TEST_CASE("A channel of the line-up keeps its number, its identities and the frequency of its carrier", "[session][values]")
{
    const std::string announced = "Rete Uno Informazione e Cultura \xC3\xA8";
    const auto channel = channel_named(announced);

    const auto mapped = ValueMapping().of(channel);

    CHECK(mapped.number == 7);
    CHECK(mapped.name == announced);
    CHECK(mapped.original_network == 0x20FA);
    CHECK(mapped.transport_stream == 0x0102);
    CHECK(mapped.service == 0x1F40);
    CHECK(mapped.frequency_hz == 546'000'000);
}

TEST_CASE("A channel with no carrier is mapped with frequency zero", "[session][values]")
{
    const application::Channel channel{{application::ScannedService{1, 2, domain::ServiceId(3), std::nullopt, ""}, 1}, nullptr};

    CHECK(ValueMapping().of(channel).frequency_hz == 0);
}

TEST_CASE("The origin of the line-up and the outcome of a scan map one to one", "[session][values]")
{
    using application::LineupOrigin;
    using application::ScanOutcome;
    CHECK(ValueMapping().of(LineupOrigin::empty) == qvntuner::LineupOrigin::empty);
    CHECK(ValueMapping().of(LineupOrigin::restored) == qvntuner::LineupOrigin::restored);
    CHECK(ValueMapping().of(LineupOrigin::scanned) == qvntuner::LineupOrigin::scanned);
    CHECK(ValueMapping().of(ScanOutcome::none) == qvntuner::ScanOutcome::none);
    CHECK(ValueMapping().of(ScanOutcome::completed) == qvntuner::ScanOutcome::completed);
    CHECK(ValueMapping().of(ScanOutcome::interrupted) == qvntuner::ScanOutcome::interrupted);
    CHECK(ValueMapping().of(ScanOutcome::nothing_found) == qvntuner::ScanOutcome::nothing_found);
}

TEST_CASE("A scan status keeps its counters, its band, its preview and its generation, and drops its issues", "[session][values]")
{
    application::ScanStatus status;
    status.running = true;
    status.asked = 3;
    status.total = 5;
    status.services = 41;
    status.outcome = application::ScanOutcome::interrupted;
    status.resumed_from = 2;
    status.band = {{*domain::Frequency::from_hertz(474'000'000), 12}, {*domain::Frequency::from_hertz(482'000'000), std::nullopt}};
    status.preview = {"Uno", "Due"};
    status.generation = 9;
    const auto issue = application::MultiplexKeyReader().read(domain::TerrestrialMultiplex(*domain::Frequency::from_hertz(474'000'000), 8'000'000, std::nullopt));
    status.issues.push_back({issue, application::TunerError::no_signal});

    const auto mapped = ValueMapping().of(status);

    CHECK(mapped.running);
    CHECK(mapped.asked == 3);
    CHECK(mapped.total == 5);
    CHECK(mapped.services == 41);
    CHECK(mapped.outcome == qvntuner::ScanOutcome::interrupted);
    CHECK(mapped.resumed_from == std::optional<std::size_t>(2));
    REQUIRE(mapped.band.size() == 2);
    CHECK(mapped.band[0].frequency_hz == 474'000'000);
    CHECK(mapped.band[0].services == std::optional<std::size_t>(12));
    CHECK(mapped.band[1].frequency_hz == 482'000'000);
    CHECK_FALSE(mapped.band[1].services);
    CHECK(mapped.preview == std::vector<std::string>{"Uno", "Due"});
    CHECK(mapped.generation == 9);
}

TEST_CASE("A tuner that is not open has no reading, and an open one keeps its measures with their units", "[session][values]")
{
    using application::SignalUnit;
    CHECK_FALSE(ValueMapping().of(0, std::nullopt));
    const application::SignalReading reading{true, application::SignalMeasure{-58'000, SignalUnit::millidecibel},
        application::SignalMeasure{29'750, SignalUnit::millidecibel}, application::SignalMeasure{87, SignalUnit::percent}};

    const auto mapped = ValueMapping().of(1, reading);

    const auto& open = testing::present(mapped);
    CHECK(open.tuner == 1);
    CHECK(open.locked);
    CHECK(testing::present(open.strength).value == -58'000);
    CHECK(testing::present(open.strength).unit == qvntuner::SignalMeasure::Unit::millidecibel);
    CHECK(testing::present(open.noise_ratio).value == 29'750);
    CHECK(testing::present(open.quality).unit == qvntuner::SignalMeasure::Unit::percent);
    const auto bare_reading = ValueMapping().of(0, application::SignalReading{false, std::nullopt, std::nullopt});
    const auto& bare = testing::present(bare_reading);
    CHECK_FALSE(bare.locked);
    CHECK_FALSE(bare.strength);
    CHECK_FALSE(bare.noise_ratio);
    CHECK_FALSE(bare.quality);
    CHECK(ValueMapping().of(SignalUnit::counter) == qvntuner::SignalMeasure::Unit::counter);
}

TEST_CASE("A device and the end of a stream map field for field", "[session][values]")
{
    const auto device = ValueMapping().of(application::TunerDevice{"Tuner \"A\"", "usb\\1", {"DVB-T", "DVB-T2"}, std::uint16_t{0x2040}, std::nullopt});
    CHECK(device.name == "Tuner \"A\"");
    CHECK(device.detail == "usb\\1");
    CHECK(device.systems == std::vector<std::string>{"DVB-T", "DVB-T2"});
    CHECK(device.vendor_id == std::optional<std::uint16_t>(0x2040));
    CHECK_FALSE(device.product_id);

    using application::StreamEnd;
    CHECK(ValueMapping().of(StreamEnd::source_ended) == qvntuner::StreamEnd::source_ended);
    CHECK(ValueMapping().of(StreamEnd::too_slow) == qvntuner::StreamEnd::too_slow);
    CHECK(ValueMapping().of(StreamEnd::idle) == qvntuner::StreamEnd::idle);
}

TEST_CASE("A passport keeps every field it read and nothing it did not", "[session][values]")
{
    using namespace application;
    auto passport = testing::full_passport();
    auto& trial = testing::present(passport.trial);
    trial.failure = TunerError::no_signal;
    trial.lock_millis.reset();

    const auto mapped = ValueMapping().of(passport);

    CHECK(mapped.schema == 1);
    CHECK(mapped.platform == qvntuner::PassportPlatform::windows);
    CHECK(mapped.ordinal == 2);
    CHECK(mapped.vendor_id == std::optional<std::uint16_t>(0x2040));
    CHECK(mapped.product_id == std::optional<std::uint16_t>(0x8268));
    CHECK(mapped.model == "Tuner");
    CHECK(mapped.driver_name == std::optional<std::string>("hcw 5.2"));
    CHECK(mapped.driver_version == std::optional<std::string>("10.0.1"));
    REQUIRE(mapped.systems.size() == 1);
    CHECK(mapped.systems[0].system == qvntuner::DeliverySystem::dvb_t2);
    const auto& frequency = testing::present(mapped.systems[0].frequency_hz);
    CHECK(frequency.min == 47'000'000);
    CHECK(frequency.max == 862'000'000);
    CHECK_FALSE(mapped.systems[0].symbol_rate);
    CHECK(mapped.systems[0].bandwidths_hz == std::vector<std::uint32_t>{7'000'000, 8'000'000});
    CHECK(mapped.systems[0].modulations == std::vector<qvntuner::Modulation>{qvntuner::Modulation::qpsk, qvntuner::Modulation::qam_256});
    CHECK(mapped.systems[0].features.multiple_plp == std::optional<bool>(true));
    CHECK_FALSE(mapped.systems[0].features.diseqc);
    CHECK(mapped.systems[0].features.fec_auto == std::optional<bool>(false));
    REQUIRE(mapped.measures.size() == 1);
    CHECK(mapped.measures[0].kind == qvntuner::MeasureKind::snr);
    CHECK(mapped.measures[0].unit == qvntuner::MeasureUnit::db);
    CHECK(mapped.measures[0].scale == qvntuner::MeasureScale::calibrated);
    CHECK(mapped.measures[0].source == qvntuner::MeasureSource::bda_vendor);
    CHECK(mapped.tuner_group == std::optional<std::uint32_t>(1));
    REQUIRE(mapped.steps.size() == 2);
    CHECK(mapped.steps[0].step == qvntuner::ProbeStepKind::topology);
    CHECK(mapped.steps[0].result == qvntuner::ProbeResult::ok);
    CHECK_FALSE(mapped.steps[0].failure);
    CHECK(mapped.steps[1].result == qvntuner::ProbeResult::failed);
    CHECK(mapped.steps[1].failure == std::optional<qvntuner::Error>(qvntuner::Error::tuner_failed));
    CHECK(mapped.notices == std::vector<qvntuner::PassportNotice>{qvntuner::PassportNotice::bda_unknown});
    const auto& tried = testing::present(mapped.trial);
    CHECK(tried.system == qvntuner::DeliverySystem::dvb_t2);
    CHECK(tried.frequency_hz == 546'000'000);
    CHECK(tried.failure == std::optional<qvntuner::Error>(qvntuner::Error::no_signal));
    CHECK_FALSE(tried.lock_millis);
}

TEST_CASE("A passport on which nothing was read maps to one on which nothing is stated", "[session][values]")
{
    const auto mapped = ValueMapping().of(testing::bare_passport());

    CHECK(mapped.platform == qvntuner::PassportPlatform::linux_dvb);
    CHECK(mapped.systems.empty());
    CHECK(mapped.measures.empty());
    CHECK(mapped.steps.empty());
    CHECK(mapped.notices.empty());
    CHECK_FALSE(mapped.driver_name);
    CHECK_FALSE(mapped.tuner_group);
    CHECK_FALSE(mapped.trial);
}
namespace {

/// @brief Checks that every enumerator of an internal vocabulary reaches the public enumerator of the same code, and that the
/// list holds them all: the value after the last one must read as unknown.
template <typename Internal, std::size_t Count>
    requires std::is_enum_v<Internal>
void expect_same_codes(const std::array<Internal, Count>& all)
{
    for (const Internal each : all) {
        INFO(application::code_of(each));
        CHECK(qvntuner::code_of(ValueMapping().of(each)) == application::code_of(each));
    }
    using Public = decltype(ValueMapping().of(std::declval<Internal>()));
    CHECK(qvntuner::code_of(static_cast<Public>(Count)) == "unknown");
}

} // namespace

TEST_CASE("Every closed vocabulary of the passport reaches the public enumerator that carries its code", "[session][values]")
{
    using namespace application;
    expect_same_codes(std::array{PassportPlatform::windows, PassportPlatform::linux_dvb, PassportPlatform::macos, PassportPlatform::network});
    expect_same_codes(std::array{DeliverySystem::dvb_s, DeliverySystem::dvb_s2, DeliverySystem::dvb_s_turbo, DeliverySystem::dvb_t,
        DeliverySystem::dvb_t2, DeliverySystem::dvb_c, DeliverySystem::dvb_c_annex_b, DeliverySystem::dvb_c_annex_c, DeliverySystem::dvb_c2,
        DeliverySystem::dvb_h, DeliverySystem::isdb_s, DeliverySystem::isdb_t, DeliverySystem::isdb_c, DeliverySystem::atsc,
        DeliverySystem::atsc_mh, DeliverySystem::dtmb, DeliverySystem::cmmb, DeliverySystem::dab, DeliverySystem::dss});
    expect_same_codes(std::array{Modulation::qpsk, Modulation::qam_16, Modulation::qam_32, Modulation::qam_64, Modulation::qam_128,
        Modulation::qam_256, Modulation::vsb_8, Modulation::vsb_16, Modulation::psk_8, Modulation::apsk_16, Modulation::apsk_32});
    expect_same_codes(std::array{MeasureKind::strength, MeasureKind::quality, MeasureKind::snr, MeasureKind::ber});
    expect_same_codes(std::array{MeasureUnit::dbm, MeasureUnit::db, MeasureUnit::percent, MeasureUnit::raw, MeasureUnit::count});
    expect_same_codes(std::array{MeasureScale::calibrated, MeasureScale::uncalibrated, MeasureScale::unknown});
    expect_same_codes(std::array{MeasureSource::bda_vendor, MeasureSource::bda_standard, MeasureSource::linux_dtv_stat,
        MeasureSource::usb_socket, MeasureSource::sat_ip});
    expect_same_codes(std::array{ProbeStepKind::open, ProbeStepKind::info, ProbeStepKind::delivery_systems, ProbeStepKind::statistics,
        ProbeStepKind::topology, ProbeStepKind::driver, ProbeStepKind::vendor_registry, ProbeStepKind::trial});
    expect_same_codes(std::array{ProbeResult::ok, ProbeResult::unsupported, ProbeResult::failed, ProbeResult::skipped});
    expect_same_codes(std::array{PassportNotice::bda_unknown, PassportNotice::bda_uncalibrated, PassportNotice::bda_malformed_id,
        PassportNotice::unknown_delivery_system, PassportNotice::statistics_not_reported, PassportNotice::quirk_applied,
        PassportNotice::statistic_scale_unknown});
}
TEST_CASE("An event of the guide keeps its times, its texts, each main genre once and the ratings that name an age", "[session][values][guide]")
{
    application::GuideEvent event{1, 2, domain::ServiceId(3), 77, std::chrono::sys_seconds(std::chrono::seconds(1'000)), std::chrono::seconds(600), "Title", "Short", {}};
    event.details.extended_description = "Long";
    event.details.content = {{6, 0, 0}, {6, 1, 0}, {0, 0, 0}, {12, 0, 0}, {10, 0, 0}};
    event.details.ratings = {{domain::CountryCode::from("FRA").value(), 15}, {domain::CountryCode::from("ESP").value(), 16}, {domain::CountryCode::from("GBR").value(), 0}};

    const auto mapped = ValueMapping().of(event);

    CHECK(mapped.event == 77);
    CHECK(mapped.start == std::chrono::sys_seconds(std::chrono::seconds(1'000)));
    CHECK(mapped.stop == std::chrono::sys_seconds(std::chrono::seconds(1'600)));
    CHECK(mapped.title == "Title");
    CHECK(mapped.description == "Short");
    CHECK(mapped.extended_description == "Long");
    CHECK(mapped.genres == std::vector<std::string>{"Music/Ballet/Dance", "Leisure hobbies"});
    REQUIRE(mapped.ratings.size() == 1);
    CHECK(mapped.ratings[0].country == "FRA");
    CHECK(mapped.ratings[0].age == 18);
}

TEST_CASE("A channel with only a next event keeps the absence of the event on the air", "[session][values][guide]")
{
    const application::GuideEvent next{1, 2, domain::ServiceId(3), 5, std::chrono::sys_seconds(std::chrono::seconds(50)), std::chrono::seconds(10), "Next", "", {}};
    const application::ChannelNow answer{application::NumberedService{application::ScannedService{1, 2, domain::ServiceId(3), std::nullopt, "Rete"}, 9}, std::nullopt, next};

    const auto mapped = ValueMapping().of(answer);

    CHECK(mapped.number == 9);
    CHECK(mapped.name == "Rete");
    CHECK_FALSE(mapped.now);
    CHECK(testing::present(mapped.next).title == "Next");
}

TEST_CASE("A comparison of the clocks keeps the skew, the instant and whether the machine is called wrong", "[session][values][guide]")
{
    const application::ClockReading right{std::chrono::seconds(120), std::chrono::sys_seconds(std::chrono::seconds(7))};
    const application::ClockReading behind{std::chrono::seconds(121), std::chrono::sys_seconds(std::chrono::seconds(8))};
    const application::ClockReading ahead{std::chrono::seconds(-121), std::chrono::sys_seconds(std::chrono::seconds(9))};

    CHECK_FALSE(ValueMapping().of(right).suspect);
    CHECK(ValueMapping().of(behind).suspect);
    CHECK(ValueMapping().of(ahead).suspect);
    CHECK(ValueMapping().of(behind).skew == std::chrono::seconds(121));
    CHECK(ValueMapping().of(ahead).observed == std::chrono::sys_seconds(std::chrono::seconds(9)));
}

TEST_CASE("Every closed vocabulary of a service reaches the public enumerator that carries its code", "[session][values][service]")
{
    const domain::ServiceVocabulary words;
    for (const auto value : domain::every_service_kind) { CHECK(qvntuner::code_of(ValueMapping().of(value)) == domain::code_of(value)); }
    for (const auto value : domain::every_video_codec) { CHECK(qvntuner::code_of(ValueMapping().of(value)) == words.name_of(value)); }
    for (const auto value : domain::every_audio_codec) { CHECK(qvntuner::code_of(ValueMapping().of(value)) == words.name_of(value)); }
    for (const auto value : domain::every_audio_purpose) { CHECK(qvntuner::code_of(ValueMapping().of(value)) == words.name_of(value)); }
    for (const auto value : domain::every_subtitle_style) { CHECK(qvntuner::code_of(ValueMapping().of(value)) == words.name_of(value)); }
    for (const auto value : domain::every_teletext_purpose) { CHECK(qvntuner::code_of(ValueMapping().of(value)) == words.name_of(value)); }
}

TEST_CASE("The code of a value of the service vocabulary that this version does not name is unknown", "[session][values][service]")
{
    CHECK(qvntuner::code_of(static_cast<qvntuner::ServiceKind>(-1)) == "unknown");
    CHECK(qvntuner::code_of(static_cast<qvntuner::VideoCodec>(-1)) == "unknown");
    CHECK(qvntuner::code_of(static_cast<qvntuner::AudioCodec>(-1)) == "unknown");
    CHECK(qvntuner::code_of(static_cast<qvntuner::AudioPurpose>(-1)) == "unknown");
    CHECK(qvntuner::code_of(static_cast<qvntuner::SubtitleStyle>(-1)) == "unknown");
    CHECK(qvntuner::code_of(static_cast<qvntuner::TeletextPurpose>(-1)) == "unknown");
    CHECK(qvntuner::code_of(static_cast<qvntuner::GuideRefreshOutcome>(-1)) == "unknown");
}

TEST_CASE("A service keeps its kind, its type, its provider, its scrambling, its picture size and each stream in order", "[session][values][service]")
{
    using domain::PacketId;
    domain::ServiceDetails details;
    details.kind = domain::ServiceKind::television;
    details.service_type = 0x19;
    details.provider = "Rai";
    details.scrambled = false;
    details.high_definition = true;
    details.components = std::vector<std::shared_ptr<const domain::ServiceComponent>>{
        std::make_shared<const domain::VideoComponent>(PacketId(0x100), domain::VideoCodec::h264),
        std::make_shared<const domain::AudioComponent>(PacketId(0x101), domain::AudioCodec::aac, domain::LanguageCode("ita"), domain::AudioPurpose::hearing_impaired),
        std::make_shared<const domain::SubtitleComponent>(PacketId(0x102), domain::LanguageCode("fra"), domain::SubtitleStyle::hard_of_hearing, std::uint16_t{3}, std::uint16_t{7}),
        std::make_shared<const domain::TeletextComponent>(PacketId(0x103), domain::LanguageCode("deu"), domain::TeletextPurpose::subtitles, domain::TeletextPage(777)),
        std::make_shared<const domain::DataComponent>(PacketId(0x104), std::uint8_t{0x0B})};

    const auto mapped = ValueMapping().of(details);

    CHECK(mapped.kind == qvntuner::ServiceKind::television);
    CHECK(mapped.service_type == std::optional<std::uint8_t>(0x19));
    CHECK(mapped.provider == "Rai");
    CHECK(mapped.scrambled == std::optional<bool>(false));
    CHECK(mapped.high_definition == std::optional<bool>(true));
    const auto& streams = testing::present(mapped.streams);
    REQUIRE(streams.size() == 5);
    const auto& video = std::get<qvntuner::VideoStream>(streams[0]);
    CHECK(video.pid == 0x100);
    CHECK(video.codec == qvntuner::VideoCodec::h264);
    const auto& audio = std::get<qvntuner::AudioStream>(streams[1]);
    CHECK(audio.pid == 0x101);
    CHECK(audio.codec == qvntuner::AudioCodec::aac);
    CHECK(audio.language == "ita");
    CHECK(audio.purpose == qvntuner::AudioPurpose::hearing_impaired);
    const auto& subtitle = std::get<qvntuner::SubtitleStream>(streams[2]);
    CHECK(subtitle.pid == 0x102);
    CHECK(subtitle.language == "fra");
    CHECK(subtitle.style == qvntuner::SubtitleStyle::hard_of_hearing);
    CHECK(subtitle.composition_page == 3);
    CHECK(subtitle.ancillary_page == 7);
    const auto& teletext = std::get<qvntuner::TeletextStream>(streams[3]);
    CHECK(teletext.pid == 0x103);
    CHECK(teletext.language == "deu");
    CHECK(teletext.purpose == qvntuner::TeletextPurpose::subtitles);
    CHECK(teletext.page == 777);
    const auto& data = std::get<qvntuner::DataStream>(streams[4]);
    CHECK(data.pid == 0x104);
    CHECK(data.stream_type == 0x0B);
}

TEST_CASE("A stream that names no language is mapped with an empty one", "[session][values][service]")
{
    const auto mapped = ValueMapping().of(domain::AudioComponent(domain::PacketId(0x101), domain::AudioCodec::mpeg, domain::LanguageCode{}, domain::AudioPurpose::unspecified));

    CHECK(std::get<qvntuner::AudioStream>(mapped).language.empty());
}

TEST_CASE("A service the tables said nothing of is mapped with everything unstated", "[session][values][service]")
{
    const auto mapped = ValueMapping().of(domain::ServiceDetails{});

    CHECK(mapped.kind == qvntuner::ServiceKind::unclassified);
    CHECK_FALSE(mapped.service_type.has_value());
    CHECK(mapped.provider.empty());
    CHECK_FALSE(mapped.scrambled.has_value());
    CHECK_FALSE(mapped.high_definition.has_value());
    CHECK_FALSE(mapped.streams.has_value());
}

TEST_CASE("A programme map that lists no stream is a list with none, which is not a map that was not read", "[session][values][service]")
{
    domain::ServiceDetails details;
    details.components = std::vector<std::shared_ptr<const domain::ServiceComponent>>{};

    const auto mapped = ValueMapping().of(details);

    CHECK(testing::present(mapped.streams).empty());
}

TEST_CASE("A programme map that holds a null stream is a violation of the precondition", "[session][values][service]")
{
    const testing::PreconditionTrap trap;
    domain::ServiceDetails details;
    details.components = std::vector<std::shared_ptr<const domain::ServiceComponent>>{nullptr};

    CHECK_THROWS_AS(testing::discard(ValueMapping().of(details)), testing::PreconditionViolation);
}

TEST_CASE("A channel carries the details of its service", "[session][values][service]")
{
    auto channel = channel_named("Rete Uno");
    channel.numbered.service.details.kind = domain::ServiceKind::radio;
    channel.numbered.service.details.provider = "Rai";

    const auto mapped = ValueMapping().of(channel);

    CHECK(mapped.details.kind == qvntuner::ServiceKind::radio);
    CHECK(mapped.details.provider == "Rai");
}

TEST_CASE("The status of a refresh of the guide keeps its counters, its outcome and the refusal of the last start", "[session][values][guide]")
{
    application::GuideRefreshStatus status;
    status.running = true;
    status.total = 5;
    status.visited = 3;
    status.skipped = 1;
    status.events = 1200;
    status.outcome = application::GuideRefreshOutcome::interrupted;
    status.start_refusal = application::GuideRefreshStartError::already_running;

    const auto mapped = ValueMapping().of(status);

    CHECK(mapped.running);
    CHECK(mapped.total == 5);
    CHECK(mapped.visited == 3);
    CHECK(mapped.skipped == 1);
    CHECK(mapped.events == 1200);
    CHECK(mapped.outcome == qvntuner::GuideRefreshOutcome::interrupted);
    CHECK(mapped.refusal == std::optional<qvntuner::Error>(qvntuner::Error::guide_refresh_running));
}

TEST_CASE("A refresh that was never refused has no refusal and every outcome maps to the one of its name", "[session][values][guide]")
{
    using application::GuideRefreshOutcome;
    CHECK_FALSE(ValueMapping().of(application::GuideRefreshStatus{}).refusal.has_value());
    CHECK(ValueMapping().of(GuideRefreshOutcome::none) == qvntuner::GuideRefreshOutcome::none);
    CHECK(ValueMapping().of(GuideRefreshOutcome::completed) == qvntuner::GuideRefreshOutcome::completed);
    CHECK(ValueMapping().of(GuideRefreshOutcome::interrupted) == qvntuner::GuideRefreshOutcome::interrupted);
    CHECK(ValueMapping().of(GuideRefreshOutcome::failed) == qvntuner::GuideRefreshOutcome::failed);
}
TEST_CASE("A channel carries the logo its service has in the catalogue and none for another", "[session][values][logo]")
{
    application::LogoArchive logos(std::make_unique<application::MemoryLogoStorage>(), std::make_shared<application::SilentDiagnostics>());
    const std::vector<std::byte> image{std::byte{0xFF}, std::byte{0xD8}, std::byte{0xFF}, std::byte{0xE0}, std::byte{0x01}};
    const auto held = logos.set({0x20FA, 0x0102, domain::ServiceId(0x1F40)}, image);
    REQUIRE(held.has_value());

    const auto with = ValueMapping().of(channel_named("Rete"), logos);
    REQUIRE(with.logo.has_value());
    CHECK(with.logo->format == qvntuner::LogoFormat::jpeg);
    CHECK(with.logo->size == 5);
    CHECK(with.logo->version == held->version);

    application::ScannedService other{0x20FA, 0x0102, domain::ServiceId(0x1F41), std::nullopt, "Altra"};
    const application::Channel channel{application::NumberedService{std::move(other), 8}, nullptr};
    CHECK_FALSE(ValueMapping().of(channel, logos).logo.has_value());
    CHECK_FALSE(ValueMapping().of(channel_named("Rete")).logo.has_value());
}

TEST_CASE("Every format of a logo reaches the public format of the same signature", "[session][values][logo]")
{
    CHECK(ValueMapping().of(application::LogoKind::png) == qvntuner::LogoFormat::png);
    CHECK(ValueMapping().of(application::LogoKind::jpeg) == qvntuner::LogoFormat::jpeg);
    CHECK(ValueMapping().of(application::LogoKind::webp) == qvntuner::LogoFormat::webp);
    for (const auto kind : {application::LogoKind::png, application::LogoKind::jpeg, application::LogoKind::webp}) {
        CHECK(qvntuner::content_type_of(ValueMapping().of(kind)) == application::LogoKinds::media_type_of(kind));
    }
}

// GCC 16 reads the moved version of a logo as uninitialized.
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmaybe-uninitialized"
#endif

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic pop
#endifinclude <array>
#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "application/guide_now.hpp"
#include "application/logo_archive.hpp"
#include "application/silent_diagnostics.hpp"
#include "application/multiplex_key.hpp"
#include "../support/discard.hpp"
#include "../support/precondition_trap.hpp"
#include "../support/present.hpp"
#include "device_passport_fixtures.hpp"
#include "domain/multiplex.hpp"
#include "domain/service_vocabulary.hpp"
#include "session/value_mapping.hpp"

using namespace qvn;
using session::ValueMapping;

namespace {

/// @brief Makes the channel of a service with a name; the name is moved in, never copied from a literal inside the aggregate.
application::Channel channel_named(std::string name)
{
    application::ScannedService service{0x20FA, 0x0102, domain::ServiceId(0x1F40), std::nullopt, std::move(name)};
    return application::Channel{application::NumberedService{std::move(service), 7},
        std::make_shared<domain::TerrestrialMultiplex>(*domain::Frequency::from_hertz(546'000'000), 8'000'000, std::nullopt)};
}

} // namespace

TEST_CASE("A channel of the line-up keeps its number, its identities and the frequency of its carrier", "[session][values]")
{
    const std::string announced = "Rete Uno Informazione e Cultura \xC3\xA8";
    const auto channel = channel_named(announced);

    const auto mapped = ValueMapping().of(channel);

    CHECK(mapped.number == 7);
    CHECK(mapped.name == announced);
    CHECK(mapped.original_network == 0x20FA);
    CHECK(mapped.transport_stream == 0x0102);
    CHECK(mapped.service == 0x1F40);
    CHECK(mapped.frequency_hz == 546'000'000);
}

TEST_CASE("A channel with no carrier is mapped with frequency zero", "[session][values]")
{
    const application::Channel channel{{application::ScannedService{1, 2, domain::ServiceId(3), std::nullopt, ""}, 1}, nullptr};

    CHECK(ValueMapping().of(channel).frequency_hz == 0);
}

TEST_CASE("The origin of the line-up and the outcome of a scan map one to one", "[session][values]")
{
    using application::LineupOrigin;
    using application::ScanOutcome;
    CHECK(ValueMapping().of(LineupOrigin::empty) == qvntuner::LineupOrigin::empty);
    CHECK(ValueMapping().of(LineupOrigin::restored) == qvntuner::LineupOrigin::restored);
    CHECK(ValueMapping().of(LineupOrigin::scanned) == qvntuner::LineupOrigin::scanned);
    CHECK(ValueMapping().of(ScanOutcome::none) == qvntuner::ScanOutcome::none);
    CHECK(ValueMapping().of(ScanOutcome::completed) == qvntuner::ScanOutcome::completed);
    CHECK(ValueMapping().of(ScanOutcome::interrupted) == qvntuner::ScanOutcome::interrupted);
    CHECK(ValueMapping().of(ScanOutcome::nothing_found) == qvntuner::ScanOutcome::nothing_found);
}

TEST_CASE("A scan status keeps its counters, its band, its preview and its generation, and drops its issues", "[session][values]")
{
    application::ScanStatus status;
    status.running = true;
    status.asked = 3;
    status.total = 5;
    status.services = 41;
    status.outcome = application::ScanOutcome::interrupted;
    status.resumed_from = 2;
    status.band = {{*domain::Frequency::from_hertz(474'000'000), 12}, {*domain::Frequency::from_hertz(482'000'000), std::nullopt}};
    status.preview = {"Uno", "Due"};
    status.generation = 9;
    const auto issue = application::MultiplexKeyReader().read(domain::TerrestrialMultiplex(*domain::Frequency::from_hertz(474'000'000), 8'000'000, std::nullopt));
    status.issues.push_back({issue, application::TunerError::no_signal});

    const auto mapped = ValueMapping().of(status);

    CHECK(mapped.running);
    CHECK(mapped.asked == 3);
    CHECK(mapped.total == 5);
    CHECK(mapped.services == 41);
    CHECK(mapped.outcome == qvntuner::ScanOutcome::interrupted);
    CHECK(mapped.resumed_from == std::optional<std::size_t>(2));
    REQUIRE(mapped.band.size() == 2);
    CHECK(mapped.band[0].frequency_hz == 474'000'000);
    CHECK(mapped.band[0].services == std::optional<std::size_t>(12));
    CHECK(mapped.band[1].frequency_hz == 482'000'000);
    CHECK_FALSE(mapped.band[1].services);
    CHECK(mapped.preview == std::vector<std::string>{"Uno", "Due"});
    CHECK(mapped.generation == 9);
}

TEST_CASE("A tuner that is not open has no reading, and an open one keeps its measures with their units", "[session][values]")
{
    using application::SignalUnit;
    CHECK_FALSE(ValueMapping().of(0, std::nullopt));
    const application::SignalReading reading{true, application::SignalMeasure{-58'000, SignalUnit::millidecibel},
        application::SignalMeasure{29'750, SignalUnit::millidecibel}, application::SignalMeasure{87, SignalUnit::percent}};

    const auto mapped = ValueMapping().of(1, reading);

    const auto& open = testing::present(mapped);
    CHECK(open.tuner == 1);
    CHECK(open.locked);
    CHECK(testing::present(open.strength).value == -58'000);
    CHECK(testing::present(open.strength).unit == qvntuner::SignalMeasure::Unit::millidecibel);
    CHECK(testing::present(open.noise_ratio).value == 29'750);
    CHECK(testing::present(open.quality).unit == qvntuner::SignalMeasure::Unit::percent);
    const auto bare_reading = ValueMapping().of(0, application::SignalReading{false, std::nullopt, std::nullopt});
    const auto& bare = testing::present(bare_reading);
    CHECK_FALSE(bare.locked);
    CHECK_FALSE(bare.strength);
    CHECK_FALSE(bare.noise_ratio);
    CHECK_FALSE(bare.quality);
    CHECK(ValueMapping().of(SignalUnit::counter) == qvntuner::SignalMeasure::Unit::counter);
}

TEST_CASE("A device and the end of a stream map field for field", "[session][values]")
{
    const auto device = ValueMapping().of(application::TunerDevice{"Tuner \"A\"", "usb\\1", {"DVB-T", "DVB-T2"}, std::uint16_t{0x2040}, std::nullopt});
    CHECK(device.name == "Tuner \"A\"");
    CHECK(device.detail == "usb\\1");
    CHECK(device.systems == std::vector<std::string>{"DVB-T", "DVB-T2"});
    CHECK(device.vendor_id == std::optional<std::uint16_t>(0x2040));
    CHECK_FALSE(device.product_id);

    using application::StreamEnd;
    CHECK(ValueMapping().of(StreamEnd::source_ended) == qvntuner::StreamEnd::source_ended);
    CHECK(ValueMapping().of(StreamEnd::too_slow) == qvntuner::StreamEnd::too_slow);
    CHECK(ValueMapping().of(StreamEnd::idle) == qvntuner::StreamEnd::idle);
}

TEST_CASE("A passport keeps every field it read and nothing it did not", "[session][values]")
{
    using namespace application;
    auto passport = testing::full_passport();
    auto& trial = testing::present(passport.trial);
    trial.failure = TunerError::no_signal;
    trial.lock_millis.reset();

    const auto mapped = ValueMapping().of(passport);

    CHECK(mapped.schema == 1);
    CHECK(mapped.platform == qvntuner::PassportPlatform::windows);
    CHECK(mapped.ordinal == 2);
    CHECK(mapped.vendor_id == std::optional<std::uint16_t>(0x2040));
    CHECK(mapped.product_id == std::optional<std::uint16_t>(0x8268));
    CHECK(mapped.model == "Tuner");
    CHECK(mapped.driver_name == std::optional<std::string>("hcw 5.2"));
    CHECK(mapped.driver_version == std::optional<std::string>("10.0.1"));
    REQUIRE(mapped.systems.size() == 1);
    CHECK(mapped.systems[0].system == qvntuner::DeliverySystem::dvb_t2);
    const auto& frequency = testing::present(mapped.systems[0].frequency_hz);
    CHECK(frequency.min == 47'000'000);
    CHECK(frequency.max == 862'000'000);
    CHECK_FALSE(mapped.systems[0].symbol_rate);
    CHECK(mapped.systems[0].bandwidths_hz == std::vector<std::uint32_t>{7'000'000, 8'000'000});
    CHECK(mapped.systems[0].modulations == std::vector<qvntuner::Modulation>{qvntuner::Modulation::qpsk, qvntuner::Modulation::qam_256});
    CHECK(mapped.systems[0].features.multiple_plp == std::optional<bool>(true));
    CHECK_FALSE(mapped.systems[0].features.diseqc);
    CHECK(mapped.systems[0].features.fec_auto == std::optional<bool>(false));
    REQUIRE(mapped.measures.size() == 1);
    CHECK(mapped.measures[0].kind == qvntuner::MeasureKind::snr);
    CHECK(mapped.measures[0].unit == qvntuner::MeasureUnit::db);
    CHECK(mapped.measures[0].scale == qvntuner::MeasureScale::calibrated);
    CHECK(mapped.measures[0].source == qvntuner::MeasureSource::bda_vendor);
    CHECK(mapped.tuner_group == std::optional<std::uint32_t>(1));
    REQUIRE(mapped.steps.size() == 2);
    CHECK(mapped.steps[0].step == qvntuner::ProbeStepKind::topology);
    CHECK(mapped.steps[0].result == qvntuner::ProbeResult::ok);
    CHECK_FALSE(mapped.steps[0].failure);
    CHECK(mapped.steps[1].result == qvntuner::ProbeResult::failed);
    CHECK(mapped.steps[1].failure == std::optional<qvntuner::Error>(qvntuner::Error::tuner_failed));
    CHECK(mapped.notices == std::vector<qvntuner::PassportNotice>{qvntuner::PassportNotice::bda_unknown});
    const auto& tried = testing::present(mapped.trial);
    CHECK(tried.system == qvntuner::DeliverySystem::dvb_t2);
    CHECK(tried.frequency_hz == 546'000'000);
    CHECK(tried.failure == std::optional<qvntuner::Error>(qvntuner::Error::no_signal));
    CHECK_FALSE(tried.lock_millis);
}

TEST_CASE("A passport on which nothing was read maps to one on which nothing is stated", "[session][values]")
{
    const auto mapped = ValueMapping().of(testing::bare_passport());

    CHECK(mapped.platform == qvntuner::PassportPlatform::linux_dvb);
    CHECK(mapped.systems.empty());
    CHECK(mapped.measures.empty());
    CHECK(mapped.steps.empty());
    CHECK(mapped.notices.empty());
    CHECK_FALSE(mapped.driver_name);
    CHECK_FALSE(mapped.tuner_group);
    CHECK_FALSE(mapped.trial);
}
namespace {

/// @brief Checks that every enumerator of an internal vocabulary reaches the public enumerator of the same code, and that the
/// list holds them all: the value after the last one must read as unknown.
template <typename Internal, std::size_t Count>
    requires std::is_enum_v<Internal>
void expect_same_codes(const std::array<Internal, Count>& all)
{
    for (const Internal each : all) {
        INFO(application::code_of(each));
        CHECK(qvntuner::code_of(ValueMapping().of(each)) == application::code_of(each));
    }
    using Public = decltype(ValueMapping().of(std::declval<Internal>()));
    CHECK(qvntuner::code_of(static_cast<Public>(Count)) == "unknown");
}

} // namespace

TEST_CASE("Every closed vocabulary of the passport reaches the public enumerator that carries its code", "[session][values]")
{
    using namespace application;
    expect_same_codes(std::array{PassportPlatform::windows, PassportPlatform::linux_dvb, PassportPlatform::macos, PassportPlatform::network});
    expect_same_codes(std::array{DeliverySystem::dvb_s, DeliverySystem::dvb_s2, DeliverySystem::dvb_s_turbo, DeliverySystem::dvb_t,
        DeliverySystem::dvb_t2, DeliverySystem::dvb_c, DeliverySystem::dvb_c_annex_b, DeliverySystem::dvb_c_annex_c, DeliverySystem::dvb_c2,
        DeliverySystem::dvb_h, DeliverySystem::isdb_s, DeliverySystem::isdb_t, DeliverySystem::isdb_c, DeliverySystem::atsc,
        DeliverySystem::atsc_mh, DeliverySystem::dtmb, DeliverySystem::cmmb, DeliverySystem::dab, DeliverySystem::dss});
    expect_same_codes(std::array{Modulation::qpsk, Modulation::qam_16, Modulation::qam_32, Modulation::qam_64, Modulation::qam_128,
        Modulation::qam_256, Modulation::vsb_8, Modulation::vsb_16, Modulation::psk_8, Modulation::apsk_16, Modulation::apsk_32});
    expect_same_codes(std::array{MeasureKind::strength, MeasureKind::quality, MeasureKind::snr, MeasureKind::ber});
    expect_same_codes(std::array{MeasureUnit::dbm, MeasureUnit::db, MeasureUnit::percent, MeasureUnit::raw, MeasureUnit::count});
    expect_same_codes(std::array{MeasureScale::calibrated, MeasureScale::uncalibrated, MeasureScale::unknown});
    expect_same_codes(std::array{MeasureSource::bda_vendor, MeasureSource::bda_standard, MeasureSource::linux_dtv_stat,
        MeasureSource::usb_socket, MeasureSource::sat_ip});
    expect_same_codes(std::array{ProbeStepKind::open, ProbeStepKind::info, ProbeStepKind::delivery_systems, ProbeStepKind::statistics,
        ProbeStepKind::topology, ProbeStepKind::driver, ProbeStepKind::vendor_registry, ProbeStepKind::trial});
    expect_same_codes(std::array{ProbeResult::ok, ProbeResult::unsupported, ProbeResult::failed, ProbeResult::skipped});
    expect_same_codes(std::array{PassportNotice::bda_unknown, PassportNotice::bda_uncalibrated, PassportNotice::bda_malformed_id,
        PassportNotice::unknown_delivery_system, PassportNotice::statistics_not_reported, PassportNotice::quirk_applied,
        PassportNotice::statistic_scale_unknown});
}
TEST_CASE("An event of the guide keeps its times, its texts, each main genre once and the ratings that name an age", "[session][values][guide]")
{
    application::GuideEvent event{1, 2, domain::ServiceId(3), 77, std::chrono::sys_seconds(std::chrono::seconds(1'000)), std::chrono::seconds(600), "Title", "Short", {}};
    event.details.extended_description = "Long";
    event.details.content = {{6, 0, 0}, {6, 1, 0}, {0, 0, 0}, {12, 0, 0}, {10, 0, 0}};
    event.details.ratings = {{domain::CountryCode::from("FRA").value(), 15}, {domain::CountryCode::from("ESP").value(), 16}, {domain::CountryCode::from("GBR").value(), 0}};

    const auto mapped = ValueMapping().of(event);

    CHECK(mapped.event == 77);
    CHECK(mapped.start == std::chrono::sys_seconds(std::chrono::seconds(1'000)));
    CHECK(mapped.stop == std::chrono::sys_seconds(std::chrono::seconds(1'600)));
    CHECK(mapped.title == "Title");
    CHECK(mapped.description == "Short");
    CHECK(mapped.extended_description == "Long");
    CHECK(mapped.genres == std::vector<std::string>{"Music/Ballet/Dance", "Leisure hobbies"});
    REQUIRE(mapped.ratings.size() == 1);
    CHECK(mapped.ratings[0].country == "FRA");
    CHECK(mapped.ratings[0].age == 18);
}

TEST_CASE("A channel with only a next event keeps the absence of the event on the air", "[session][values][guide]")
{
    const application::GuideEvent next{1, 2, domain::ServiceId(3), 5, std::chrono::sys_seconds(std::chrono::seconds(50)), std::chrono::seconds(10), "Next", "", {}};
    const application::ChannelNow answer{application::NumberedService{application::ScannedService{1, 2, domain::ServiceId(3), std::nullopt, "Rete"}, 9}, std::nullopt, next};

    const auto mapped = ValueMapping().of(answer);

    CHECK(mapped.number == 9);
    CHECK(mapped.name == "Rete");
    CHECK_FALSE(mapped.now);
    CHECK(testing::present(mapped.next).title == "Next");
}

TEST_CASE("A comparison of the clocks keeps the skew, the instant and whether the machine is called wrong", "[session][values][guide]")
{
    const application::ClockReading right{std::chrono::seconds(120), std::chrono::sys_seconds(std::chrono::seconds(7))};
    const application::ClockReading behind{std::chrono::seconds(121), std::chrono::sys_seconds(std::chrono::seconds(8))};
    const application::ClockReading ahead{std::chrono::seconds(-121), std::chrono::sys_seconds(std::chrono::seconds(9))};

    CHECK_FALSE(ValueMapping().of(right).suspect);
    CHECK(ValueMapping().of(behind).suspect);
    CHECK(ValueMapping().of(ahead).suspect);
    CHECK(ValueMapping().of(behind).skew == std::chrono::seconds(121));
    CHECK(ValueMapping().of(ahead).observed == std::chrono::sys_seconds(std::chrono::seconds(9)));
}

TEST_CASE("Every closed vocabulary of a service reaches the public enumerator that carries its code", "[session][values][service]")
{
    const domain::ServiceVocabulary words;
    for (const auto value : domain::every_service_kind) { CHECK(qvntuner::code_of(ValueMapping().of(value)) == domain::code_of(value)); }
    for (const auto value : domain::every_video_codec) { CHECK(qvntuner::code_of(ValueMapping().of(value)) == words.name_of(value)); }
    for (const auto value : domain::every_audio_codec) { CHECK(qvntuner::code_of(ValueMapping().of(value)) == words.name_of(value)); }
    for (const auto value : domain::every_audio_purpose) { CHECK(qvntuner::code_of(ValueMapping().of(value)) == words.name_of(value)); }
    for (const auto value : domain::every_subtitle_style) { CHECK(qvntuner::code_of(ValueMapping().of(value)) == words.name_of(value)); }
    for (const auto value : domain::every_teletext_purpose) { CHECK(qvntuner::code_of(ValueMapping().of(value)) == words.name_of(value)); }
}

TEST_CASE("The code of a value of the service vocabulary that this version does not name is unknown", "[session][values][service]")
{
    CHECK(qvntuner::code_of(static_cast<qvntuner::ServiceKind>(-1)) == "unknown");
    CHECK(qvntuner::code_of(static_cast<qvntuner::VideoCodec>(-1)) == "unknown");
    CHECK(qvntuner::code_of(static_cast<qvntuner::AudioCodec>(-1)) == "unknown");
    CHECK(qvntuner::code_of(static_cast<qvntuner::AudioPurpose>(-1)) == "unknown");
    CHECK(qvntuner::code_of(static_cast<qvntuner::SubtitleStyle>(-1)) == "unknown");
    CHECK(qvntuner::code_of(static_cast<qvntuner::TeletextPurpose>(-1)) == "unknown");
    CHECK(qvntuner::code_of(static_cast<qvntuner::GuideRefreshOutcome>(-1)) == "unknown");
}

TEST_CASE("A service keeps its kind, its type, its provider, its scrambling, its picture size and each stream in order", "[session][values][service]")
{
    using domain::PacketId;
    domain::ServiceDetails details;
    details.kind = domain::ServiceKind::television;
    details.service_type = 0x19;
    details.provider = "Rai";
    details.scrambled = false;
    details.high_definition = true;
    details.components = std::vector<std::shared_ptr<const domain::ServiceComponent>>{
        std::make_shared<const domain::VideoComponent>(PacketId(0x100), domain::VideoCodec::h264),
        std::make_shared<const domain::AudioComponent>(PacketId(0x101), domain::AudioCodec::aac, domain::LanguageCode("ita"), domain::AudioPurpose::hearing_impaired),
        std::make_shared<const domain::SubtitleComponent>(PacketId(0x102), domain::LanguageCode("fra"), domain::SubtitleStyle::hard_of_hearing, std::uint16_t{3}, std::uint16_t{7}),
        std::make_shared<const domain::TeletextComponent>(PacketId(0x103), domain::LanguageCode("deu"), domain::TeletextPurpose::subtitles, domain::TeletextPage(777)),
        std::make_shared<const domain::DataComponent>(PacketId(0x104), std::uint8_t{0x0B})};

    const auto mapped = ValueMapping().of(details);

    CHECK(mapped.kind == qvntuner::ServiceKind::television);
    CHECK(mapped.service_type == std::optional<std::uint8_t>(0x19));
    CHECK(mapped.provider == "Rai");
    CHECK(mapped.scrambled == std::optional<bool>(false));
    CHECK(mapped.high_definition == std::optional<bool>(true));
    const auto& streams = testing::present(mapped.streams);
    REQUIRE(streams.size() == 5);
    const auto& video = std::get<qvntuner::VideoStream>(streams[0]);
    CHECK(video.pid == 0x100);
    CHECK(video.codec == qvntuner::VideoCodec::h264);
    const auto& audio = std::get<qvntuner::AudioStream>(streams[1]);
    CHECK(audio.pid == 0x101);
    CHECK(audio.codec == qvntuner::AudioCodec::aac);
    CHECK(audio.language == "ita");
    CHECK(audio.purpose == qvntuner::AudioPurpose::hearing_impaired);
    const auto& subtitle = std::get<qvntuner::SubtitleStream>(streams[2]);
    CHECK(subtitle.pid == 0x102);
    CHECK(subtitle.language == "fra");
    CHECK(subtitle.style == qvntuner::SubtitleStyle::hard_of_hearing);
    CHECK(subtitle.composition_page == 3);
    CHECK(subtitle.ancillary_page == 7);
    const auto& teletext = std::get<qvntuner::TeletextStream>(streams[3]);
    CHECK(teletext.pid == 0x103);
    CHECK(teletext.language == "deu");
    CHECK(teletext.purpose == qvntuner::TeletextPurpose::subtitles);
    CHECK(teletext.page == 777);
    const auto& data = std::get<qvntuner::DataStream>(streams[4]);
    CHECK(data.pid == 0x104);
    CHECK(data.stream_type == 0x0B);
}

TEST_CASE("A stream that names no language is mapped with an empty one", "[session][values][service]")
{
    const auto mapped = ValueMapping().of(domain::AudioComponent(domain::PacketId(0x101), domain::AudioCodec::mpeg, domain::LanguageCode{}, domain::AudioPurpose::unspecified));

    CHECK(std::get<qvntuner::AudioStream>(mapped).language.empty());
}

TEST_CASE("A service the tables said nothing of is mapped with everything unstated", "[session][values][service]")
{
    const auto mapped = ValueMapping().of(domain::ServiceDetails{});

    CHECK(mapped.kind == qvntuner::ServiceKind::unclassified);
    CHECK_FALSE(mapped.service_type.has_value());
    CHECK(mapped.provider.empty());
    CHECK_FALSE(mapped.scrambled.has_value());
    CHECK_FALSE(mapped.high_definition.has_value());
    CHECK_FALSE(mapped.streams.has_value());
}

TEST_CASE("A programme map that lists no stream is a list with none, which is not a map that was not read", "[session][values][service]")
{
    domain::ServiceDetails details;
    details.components = std::vector<std::shared_ptr<const domain::ServiceComponent>>{};

    const auto mapped = ValueMapping().of(details);

    CHECK(testing::present(mapped.streams).empty());
}

TEST_CASE("A programme map that holds a null stream is a violation of the precondition", "[session][values][service]")
{
    const testing::PreconditionTrap trap;
    domain::ServiceDetails details;
    details.components = std::vector<std::shared_ptr<const domain::ServiceComponent>>{nullptr};

    CHECK_THROWS_AS(testing::discard(ValueMapping().of(details)), testing::PreconditionViolation);
}

TEST_CASE("A channel carries the details of its service", "[session][values][service]")
{
    auto channel = channel_named("Rete Uno");
    channel.numbered.service.details.kind = domain::ServiceKind::radio;
    channel.numbered.service.details.provider = "Rai";

    const auto mapped = ValueMapping().of(channel);

    CHECK(mapped.details.kind == qvntuner::ServiceKind::radio);
    CHECK(mapped.details.provider == "Rai");
}

TEST_CASE("The status of a refresh of the guide keeps its counters, its outcome and the refusal of the last start", "[session][values][guide]")
{
    application::GuideRefreshStatus status;
    status.running = true;
    status.total = 5;
    status.visited = 3;
    status.skipped = 1;
    status.events = 1200;
    status.outcome = application::GuideRefreshOutcome::interrupted;
    status.start_refusal = application::GuideRefreshStartError::already_running;

    const auto mapped = ValueMapping().of(status);

    CHECK(mapped.running);
    CHECK(mapped.total == 5);
    CHECK(mapped.visited == 3);
    CHECK(mapped.skipped == 1);
    CHECK(mapped.events == 1200);
    CHECK(mapped.outcome == qvntuner::GuideRefreshOutcome::interrupted);
    CHECK(mapped.refusal == std::optional<qvntuner::Error>(qvntuner::Error::guide_refresh_running));
}

TEST_CASE("A refresh that was never refused has no refusal and every outcome maps to the one of its name", "[session][values][guide]")
{
    using application::GuideRefreshOutcome;
    CHECK_FALSE(ValueMapping().of(application::GuideRefreshStatus{}).refusal.has_value());
    CHECK(ValueMapping().of(GuideRefreshOutcome::none) == qvntuner::GuideRefreshOutcome::none);
    CHECK(ValueMapping().of(GuideRefreshOutcome::completed) == qvntuner::GuideRefreshOutcome::completed);
    CHECK(ValueMapping().of(GuideRefreshOutcome::interrupted) == qvntuner::GuideRefreshOutcome::interrupted);
    CHECK(ValueMapping().of(GuideRefreshOutcome::failed) == qvntuner::GuideRefreshOutcome::failed);
}
TEST_CASE("A channel carries the logo its service has in the catalogue and none for another", "[session][values][logo]")
{
    application::LogoArchive logos(std::make_unique<application::MemoryLogoStorage>(), std::make_shared<application::SilentDiagnostics>());
    const std::vector<std::byte> image{std::byte{0xFF}, std::byte{0xD8}, std::byte{0xFF}, std::byte{0xE0}, std::byte{0x01}};
    const auto held = logos.set({0x20FA, 0x0102, domain::ServiceId(0x1F40)}, image);
    REQUIRE(held.has_value());

    const auto with = ValueMapping().of(channel_named("Rete"), logos);
    REQUIRE(with.logo.has_value());
    CHECK(with.logo->format == qvntuner::LogoFormat::jpeg);
    CHECK(with.logo->size == 5);
    CHECK(with.logo->version == held->version);

    application::ScannedService other{0x20FA, 0x0102, domain::ServiceId(0x1F41), std::nullopt, "Altra"};
    const application::Channel channel{application::NumberedService{std::move(other), 8}, nullptr};
    CHECK_FALSE(ValueMapping().of(channel, logos).logo.has_value());
    CHECK_FALSE(ValueMapping().of(channel_named("Rete")).logo.has_value());
}

TEST_CASE("Every format of a logo reaches the public format of the same signature", "[session][values][logo]")
{
    CHECK(ValueMapping().of(application::LogoKind::png) == qvntuner::LogoFormat::png);
    CHECK(ValueMapping().of(application::LogoKind::jpeg) == qvntuner::LogoFormat::jpeg);
    CHECK(ValueMapping().of(application::LogoKind::webp) == qvntuner::LogoFormat::webp);
    for (const auto kind : {application::LogoKind::png, application::LogoKind::jpeg, application::LogoKind::webp}) {
        CHECK(qvntuner::content_type_of(ValueMapping().of(kind)) == application::LogoKinds::media_type_of(kind));
    }
}

TEST_CASE("A logo keeps its image byte for byte and its version as text", "[session][values][logo]")
{
    const auto mapped = ValueMapping().of(application::StoredLogo{{application::LogoKind::webp, 4, "0123456789abcdef0123456789abcdef"},
        {std::byte{0x00}, std::byte{0x7F}, std::byte{0x80}, std::byte{0xFF}}});

    CHECK(mapped.bytes == std::vector<std::uint8_t>{0x00, 0x7F, 0x80, 0xFF});
    CHECK(mapped.info.format == qvntuner::LogoFormat::webp);
    CHECK(mapped.info.size == 4);
    CHECK(mapped.info.version == "0123456789abcdef0123456789abcdef");
}