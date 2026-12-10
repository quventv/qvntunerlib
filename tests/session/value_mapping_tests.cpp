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
