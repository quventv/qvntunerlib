#include <array>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "application/multiplex_key.hpp"
#include "domain/multiplex.hpp"
#include "session/value_mapping.hpp"

using namespace qvn;
using session::ValueMapping;

TEST_CASE("A channel of the line-up keeps its number, its identities and the frequency of its carrier", "[session][values]")
{
    const application::ScannedService service{0x20FA, 0x0102, domain::ServiceId(0x1F40), std::nullopt, "Rete Uno \xC3\xA8"};
    const application::Channel channel{{service, 7},
        std::make_shared<domain::TerrestrialMultiplex>(*domain::Frequency::from_hertz(546'000'000), 8'000'000, std::nullopt)};

    const auto mapped = ValueMapping().of(channel);

    CHECK(mapped.number == 7);
    CHECK(mapped.name == "Rete Uno \xC3\xA8");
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

    REQUIRE(mapped);
    CHECK(mapped->tuner == 1);
    CHECK(mapped->locked);
    REQUIRE(mapped->strength);
    CHECK(mapped->strength->value == -58'000);
    CHECK(mapped->strength->unit == qvntuner::SignalMeasure::Unit::millidecibel);
    REQUIRE(mapped->noise_ratio);
    CHECK(mapped->noise_ratio->value == 29'750);
    REQUIRE(mapped->quality);
    CHECK(mapped->quality->unit == qvntuner::SignalMeasure::Unit::percent);
    const auto bare = ValueMapping().of(0, application::SignalReading{false, std::nullopt, std::nullopt});
    REQUIRE(bare);
    CHECK_FALSE(bare->locked);
    CHECK_FALSE(bare->strength);
    CHECK_FALSE(bare->noise_ratio);
    CHECK_FALSE(bare->quality);
    CHECK(ValueMapping().of(SignalUnit::counter) == qvntuner::SignalMeasure::Unit::counter);
}

TEST_CASE("A device, the end of a stream and a recording lease map field for field", "[session][values]")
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

    const auto lease = ValueMapping().of(application::RecordingLease{"0123", 12, 1});
    CHECK(lease.id == "0123");
    CHECK(lease.channel == 12);
    CHECK(lease.tuner == 1);
}

TEST_CASE("A passport keeps every field it read, each vocabulary written as its document code, and nothing it did not", "[session][values]")
{
    using namespace application;
    DevicePassport passport{.platform = PassportPlatform::windows,
        .device = {.ordinal = 2, .vendor_id = 0x2040, .product_id = std::nullopt, .model = DeviceText("Tuner"),
            .driver = {DeviceText("hcw 5.2"), std::nullopt}},
        .systems = {}, .measures = {}, .shared_demodulator_group = 1, .steps = {}, .notices = {PassportNotice::bda_unknown}, .trial = std::nullopt};
    passport.systems.push_back({DeliverySystem::dvb_t2, ValueRange{47'000'000, 862'000'000}, std::nullopt, {7'000'000, 8'000'000},
        {Modulation::qpsk, Modulation::qam_256}, {.multiple_plp = true, .diseqc = std::nullopt, .fec_auto = false}});
    passport.measures.push_back({MeasureKind::snr, MeasureUnit::db, MeasureScale::calibrated, MeasureSource::bda_vendor});
    passport.steps.push_back({ProbeStepKind::topology, ProbeResult::ok, std::nullopt});
    passport.steps.push_back({ProbeStepKind::statistics, ProbeResult::failed, TunerError::busy});
    passport.trial = TrialResult{DeliverySystem::dvb_t2, 546'000'000, TunerError::no_signal, std::nullopt};

    const auto mapped = ValueMapping().of(passport);

    CHECK(mapped.schema == 1);
    CHECK(mapped.platform == "windows");
    CHECK(mapped.ordinal == 2);
    CHECK(mapped.vendor_id == std::optional<std::uint16_t>(0x2040));
    CHECK_FALSE(mapped.product_id);
    CHECK(mapped.model == "Tuner");
    CHECK(mapped.driver_name == std::optional<std::string>("hcw 5.2"));
    CHECK_FALSE(mapped.driver_version);
    REQUIRE(mapped.systems.size() == 1);
    CHECK(mapped.systems[0].name == "DVB-T2");
    REQUIRE(mapped.systems[0].frequency_hz);
    CHECK(mapped.systems[0].frequency_hz->min == 47'000'000);
    CHECK(mapped.systems[0].frequency_hz->max == 862'000'000);
    CHECK_FALSE(mapped.systems[0].symbol_rate);
    CHECK(mapped.systems[0].bandwidths_hz == std::vector<std::uint32_t>{7'000'000, 8'000'000});
    CHECK(mapped.systems[0].modulations == std::vector<std::string>{"QPSK", "256-QAM"});
    CHECK(mapped.systems[0].features.multiple_plp == std::optional<bool>(true));
    CHECK_FALSE(mapped.systems[0].features.diseqc);
    CHECK(mapped.systems[0].features.fec_auto == std::optional<bool>(false));
    REQUIRE(mapped.measures.size() == 1);
    CHECK(mapped.measures[0].kind == "snr");
    CHECK(mapped.measures[0].unit == "dB");
    CHECK(mapped.measures[0].scale == "calibrated");
    CHECK(mapped.measures[0].source == "bda-vendor");
    CHECK(mapped.shared_demodulator_group == std::optional<std::uint32_t>(1));
    REQUIRE(mapped.steps.size() == 2);
    CHECK(mapped.steps[0].step == "topology");
    CHECK(mapped.steps[0].result == "ok");
    CHECK_FALSE(mapped.steps[0].code);
    CHECK(mapped.steps[1].result == "failed");
    CHECK(mapped.steps[1].code == std::optional<std::string>("tuner.busy"));
    CHECK(mapped.notices == std::vector<std::string>{"BDA_UNKNOWN"});
    REQUIRE(mapped.trial);
    CHECK(mapped.trial->system == "DVB-T2");
    CHECK(mapped.trial->frequency_hz == 546'000'000);
    CHECK(mapped.trial->failure == std::optional<std::string>("tuner.no_signal"));
    CHECK_FALSE(mapped.trial->lock_millis);
}

TEST_CASE("A passport on which nothing was read maps to one on which nothing is stated", "[session][values]")
{
    using namespace application;
    const DevicePassport bare{.platform = PassportPlatform::linux_dvb,
        .device = {.ordinal = 0, .vendor_id = std::nullopt, .product_id = std::nullopt, .model = DeviceText("Tuner"), .driver = {}},
        .systems = {}, .measures = {}, .shared_demodulator_group = std::nullopt, .steps = {}, .notices = {}, .trial = std::nullopt};

    const auto mapped = ValueMapping().of(bare);

    CHECK(mapped.platform == "linux");
    CHECK(mapped.systems.empty());
    CHECK(mapped.measures.empty());
    CHECK(mapped.steps.empty());
    CHECK(mapped.notices.empty());
    CHECK_FALSE(mapped.driver_name);
    CHECK_FALSE(mapped.shared_demodulator_group);
    CHECK_FALSE(mapped.trial);
}