#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "../support/quiet_parts.hpp"
#include "../support/recording_telemetry.hpp"
#include "adapters/simulated/simulated_backend.hpp"
#include "application/guide_store.hpp"
#include "application/signal_board.hpp"
#include "simulated_fixtures.hpp"

using namespace qvn;
using namespace qvn::adapters;
using application::DeliverySystem;
using application::TunerError;
using testing::carrier_at;
using testing::hertz;
using testing::passport_of;

namespace {

/// @brief The frequency of the carrier of the cases.
constexpr std::uint64_t channel = 546'000'000;

/// @brief Makes a terrestrial multiplex.
/// @param at The frequency.
/// @return The multiplex.
domain::TerrestrialMultiplex mux(std::uint64_t at = channel)
{
    return domain::TerrestrialMultiplex(hertz(at), 8'000'000, std::nullopt);
}

/// @brief Makes a backend of a terrestrial tuner and a cable tuner.
/// @return The backend.
std::unique_ptr<SimulatedBackend> two_tuners()
{
    auto first = passport_of(DeliverySystem::dvb_t);
    first.device.vendor_id = 0x2040;
    first.device.product_id = 0x8268;
    auto second = passport_of(DeliverySystem::dvb_c);
    second.device.model = application::DeviceText("Cable stick");
    return testing::backend_of({first, second}, {carrier_at(channel, 7)});
}

} // namespace

TEST_CASE("The backend has one tuner for each passport", "[simulated][backend]")
{
    CHECK(two_tuners()->tuners() == 2);
}

TEST_CASE("The inventory lists each passport as a device with its systems and identifiers", "[simulated][backend]")
{
    const auto backend = two_tuners();

    const auto devices = backend->inventory()->list();

    REQUIRE(devices.has_value());
    REQUIRE(devices->size() == 2);
    CHECK((*devices)[0].name == "Tuner");
    CHECK((*devices)[0].systems == std::vector<std::string>{"DVB-T"});
    CHECK((*devices)[0].vendor_id.value_or(0) == 0x2040);
    CHECK((*devices)[0].product_id.value_or(0) == 0x8268);
    CHECK((*devices)[1].systems == std::vector<std::string>{"DVB-C"});
    CHECK_FALSE((*devices)[1].vendor_id.has_value());
}

TEST_CASE("A tuner tunes and reads the services of the carrier", "[simulated][backend]")
{
    const auto backend = two_tuners();
    const auto tuner = backend->tuner(0);

    REQUIRE(tuner->tune(mux(), nullptr).has_value());
    const auto services = tuner->read_services();

    REQUIRE(services.has_value());
    REQUIRE(services->size() == 1);
    CHECK((*services)[0].service.value() == 7);
    CHECK((*services)[0].name == "Service");
}

TEST_CASE("Services cannot be read before a tuning or after a refused one", "[simulated][backend]")
{
    const auto backend = two_tuners();
    const auto tuner = backend->tuner(0);

    const auto before = tuner->read_services();
    REQUIRE(tuner->tune(mux(), nullptr).has_value());
    const auto refused = tuner->tune(mux(channel + 8'000'000), nullptr);
    const auto after = tuner->read_services();

    REQUIRE_FALSE(before.has_value());
    CHECK(before.error() == TunerError::no_signal);
    REQUIRE_FALSE(refused.has_value());
    CHECK(refused.error() == TunerError::no_signal);
    REQUIRE_FALSE(after.has_value());
    CHECK(after.error() == TunerError::no_signal);
}

TEST_CASE("A tuner of a device that lacks the system refuses it", "[simulated][backend]")
{
    const auto backend = two_tuners();

    const auto tuned = backend->tuner(1)->tune(mux(), nullptr);

    REQUIRE_FALSE(tuned.has_value());
    CHECK(tuned.error() == TunerError::failed);
}

TEST_CASE("A tuner past the last device is gone", "[simulated][backend]")
{
    const auto backend = two_tuners();

    const auto tuned = backend->tuner(2)->tune(mux(), nullptr);

    REQUIRE_FALSE(tuned.has_value());
    CHECK(tuned.error() == TunerError::gone);
}

TEST_CASE("Destroying a tuner lets go of what it held", "[simulated][backend]")
{
    const auto backend = testing::backend_of({passport_of(DeliverySystem::dvb_t, {47'000'000, 862'000'000}, 1), passport_of(DeliverySystem::dvb_t, {47'000'000, 862'000'000}, 1)},
        {carrier_at(channel, 7), carrier_at(channel + 8'000'000, 8)});
    auto first = backend->tuner(0);
    REQUIRE(first->tune(mux(), nullptr).has_value());
    const auto second = backend->tuner(1);
    REQUIRE_FALSE(second->tune(mux(channel + 8'000'000), nullptr).has_value());

    first.reset();

    CHECK(second->tune(mux(channel + 8'000'000), nullptr).has_value());
}

TEST_CASE("A reception starts a stream that publishes the packets of the carrier and stops it", "[simulated][backend]")
{
    auto carrier = carrier_at(channel, 7);
    carrier.packets = {0x47, 0x01, 0x02};
    const auto backend = testing::backend_of({passport_of(DeliverySystem::dvb_t, {47'000'000, 862'000'000}, 1), passport_of(DeliverySystem::dvb_t, {47'000'000, 862'000'000}, 1)},
        {carrier, carrier_at(channel + 8'000'000, 8)});
    testing::RecordingTelemetry telemetry;
    application::GuideStore events(8, telemetry);
    application::SignalBoard signal(2);
    const testing::QuietParts quiet(events, signal);
    const auto reception = backend->reception(quiet.parts());
    application::PacketFanOut fan_out(1024);
    const auto reader = fan_out.subscribe();
    auto stream = reception->stream(0, fan_out);

    REQUIRE(stream->start(mux()).has_value());
    const auto packets = reader->read(std::chrono::milliseconds(100));

    REQUIRE(packets.has_value());
    CHECK(*packets == std::vector<std::uint8_t>{0x47, 0x01, 0x02});
    CHECK_FALSE(backend->tuner(1)->tune(mux(channel + 8'000'000), nullptr).has_value());
    stream->stop();
    CHECK(backend->tuner(1)->tune(mux(channel + 8'000'000), nullptr).has_value());
}

TEST_CASE("A stream refuses a carrier the device cannot tune and publishes nothing", "[simulated][backend]")
{
    const auto backend = two_tuners();
    testing::RecordingTelemetry telemetry;
    application::GuideStore events(8, telemetry);
    application::SignalBoard signal(2);
    const testing::QuietParts quiet(events, signal);
    const auto reception = backend->reception(quiet.parts());
    application::PacketFanOut fan_out(1024);
    const auto reader = fan_out.subscribe();
    auto stream = reception->stream(1, fan_out);

    const auto started = stream->start(mux());

    REQUIRE_FALSE(started.has_value());
    CHECK(started.error() == TunerError::failed);
    CHECK(reader->read(std::chrono::milliseconds(5)).error() == application::StreamEnd::idle);
}

TEST_CASE("The service filter keeps every packet it is given", "[simulated][backend]")
{
    const auto backend = two_tuners();
    testing::RecordingTelemetry telemetry;
    application::GuideStore events(8, telemetry);
    application::SignalBoard signal(2);
    const testing::QuietParts quiet(events, signal);
    const auto filter = backend->reception(quiet.parts())->filter(domain::ServiceId(7));
    std::vector<std::uint8_t> kept{9};

    filter->filter(std::vector<std::uint8_t>{1, 2, 3}, kept);

    CHECK(kept == std::vector<std::uint8_t>{9, 1, 2, 3});
}

TEST_CASE("Two carriers on one frequency are refused by the backend", "[simulated][backend]")
{
    const auto made = SimulatedBackend::make({passport_of(DeliverySystem::dvb_t)}, {carrier_at(channel, 7), carrier_at(channel, 8)});

    REQUIRE_FALSE(made.has_value());
    CHECK(made.error() == SimulationFault::duplicate_carrier);
}

TEST_CASE("Two devices of one model are told apart by position and one of its own model is not", "[simulated][backend]")
{
    const auto backend = testing::backend_of({passport_of(DeliverySystem::dvb_t), passport_of(DeliverySystem::dvb_t), [] {
                                  auto other = passport_of(DeliverySystem::dvb_c);
                                  other.device.model = application::DeviceText("Cable stick");
                                  return other;
                              }()},
        {carrier_at(channel, 7)});

    const auto devices = backend->inventory()->list();

    REQUIRE(devices.has_value());
    REQUIRE(devices->size() == 3);
    CHECK((*devices)[0].name == "Tuner #0");
    CHECK((*devices)[1].name == "Tuner #1");
    CHECK((*devices)[2].name == "Cable stick");
}

TEST_CASE("A tuner destroyed on the index of an active stream does not free the stream's carrier", "[simulated][backend]")
{
    const auto backend = testing::backend_of({passport_of(DeliverySystem::dvb_t, {47'000'000, 862'000'000}, 1), passport_of(DeliverySystem::dvb_t, {47'000'000, 862'000'000}, 1)},
        {carrier_at(channel, 7), carrier_at(channel + 8'000'000, 8)});
    testing::RecordingTelemetry telemetry;
    application::GuideStore events(8, telemetry);
    application::SignalBoard signal(2);
    const testing::QuietParts quiet(events, signal);
    const auto reception = backend->reception(quiet.parts());
    application::PacketFanOut fan_out(1024);
    auto stream = reception->stream(0, fan_out);
    REQUIRE(stream->start(mux()).has_value());

    backend->tuner(0).reset();

    const auto other = backend->tuner(1)->tune(mux(channel + 8'000'000), nullptr);
    REQUIRE_FALSE(other.has_value());
    CHECK(other.error() == TunerError::busy);
}

TEST_CASE("A backend built with no exclusion of groups lets two tuners hold two carriers", "[simulated][backend]")
{
    const auto backend = testing::backend_of({passport_of(DeliverySystem::dvb_t, {47'000'000, 862'000'000}, 1), passport_of(DeliverySystem::dvb_t, {47'000'000, 862'000'000}, 1)},
        {carrier_at(channel, 7), carrier_at(channel + 8'000'000, 8)}, SimulatedRules{.groups = TunerGroups::independent});
    const auto first = backend->tuner(0);
    const auto second = backend->tuner(1);

    REQUIRE(first->tune(mux(), nullptr).has_value());
    CHECK(second->tune(mux(channel + 8'000'000), nullptr).has_value());
}