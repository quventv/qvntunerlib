#include <cstdint>
#include <optional>
#include <stdexcept>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "../support/precondition_trap.hpp"
#include "adapters/simulated/simulated_air.hpp"
#include "simulated_fixtures.hpp"

using namespace qvn;
using namespace qvn::adapters;
using application::DeliverySystem;
using application::TunerError;
using domain::CableMultiplex;
using domain::Plp;
using domain::TerrestrialGeneration;
using domain::TerrestrialMultiplex;
using testing::air_of;
using testing::carrier_at;
using testing::hertz;
using testing::passport_of;

namespace {

/// @brief The frequency of the carrier of the cases.
constexpr std::uint64_t channel = 546'000'000;

/// @brief Makes a first generation terrestrial multiplex.
/// @param at The frequency.
/// @param bandwidth The bandwidth.
/// @return The multiplex.
domain::TerrestrialMultiplex first_generation(std::uint64_t at = channel, std::uint32_t bandwidth = 8'000'000)
{
    return TerrestrialMultiplex(hertz(at), bandwidth, std::nullopt);
}

} // namespace

TEST_CASE("A device tunes a carrier of a system it lists and gets what is on the air", "[simulated]")
{
    const auto air = air_of({passport_of(DeliverySystem::dvb_t)}, {carrier_at(channel, 7)});

    const auto carrier = air->tune(0, air.alone, first_generation());

    REQUIRE(carrier.has_value());
    CHECK((*carrier)->frequency_hertz == channel);
    CHECK((*carrier)->services.size() == 1);
}

TEST_CASE("A system the passport does not list is refused as failed", "[simulated]")
{
    const auto air = air_of({passport_of(DeliverySystem::dvb_c)}, {carrier_at(channel, 7)});

    const auto carrier = air->tune(0, air.alone, first_generation());

    REQUIRE_FALSE(carrier.has_value());
    CHECK(carrier.error() == TunerError::failed);
}

TEST_CASE("The generation of a multiplex picks the system it needs", "[simulated]")
{
    const auto air = air_of({passport_of(DeliverySystem::dvb_t)}, {carrier_at(channel, 7)});
    const TerrestrialMultiplex second(hertz(channel), 8'000'000, std::nullopt, TerrestrialGeneration::second);

    CHECK(air->tune(0, air.alone, first_generation()).has_value());
    const auto refused = air->tune(0, air.alone, second);

    REQUIRE_FALSE(refused.has_value());
    CHECK(refused.error() == TunerError::failed);
}

TEST_CASE("A frequency, a bandwidth or a symbol rate outside the passport is refused as failed", "[simulated]")
{
    const auto air = air_of({passport_of(DeliverySystem::dvb_t, {470'000'000, 600'000'000}), passport_of(DeliverySystem::dvb_c, {47'000'000, 862'000'000})},
        {carrier_at(channel, 7), carrier_at(800'000'000, 8)});

    const auto high = air->tune(0, air.alone, first_generation(800'000'000));
    const auto narrow = air->tune(0, air.alone, first_generation(channel, 7'000'000));
    const auto fast = air->tune(1, air.alone, CableMultiplex(hertz(800'000'000), 6'900'000));

    REQUIRE_FALSE(high.has_value());
    CHECK(high.error() == TunerError::failed);
    REQUIRE_FALSE(narrow.has_value());
    CHECK(narrow.error() == TunerError::failed);
    CHECK(fast.has_value());
}

TEST_CASE("A symbol rate range of the passport is honoured", "[simulated]")
{
    auto cable = passport_of(DeliverySystem::dvb_c);
    cable.systems[0].symbol_rate = application::ValueRange{1'000'000, 7'000'000};
    const auto air = air_of({cable}, {carrier_at(channel, 7)});

    CHECK(air->tune(0, air.alone, CableMultiplex(hertz(channel), 6'900'000)).has_value());
    const auto too_fast = air->tune(0, air.alone, CableMultiplex(hertz(channel), 7'000'001));

    REQUIRE_FALSE(too_fast.has_value());
    CHECK(too_fast.error() == TunerError::failed);
}

TEST_CASE("A stream with a PLP needs a device that selects pipes", "[simulated]")
{
    auto plain = passport_of(DeliverySystem::dvb_t2);
    auto capable = passport_of(DeliverySystem::dvb_t2);
    capable.systems[0].features.multiple_plp = true;
    auto unknown = passport_of(DeliverySystem::dvb_t2);
    unknown.systems[0].features.multiple_plp = std::nullopt;
    const auto air = air_of({plain, capable, unknown}, {carrier_at(channel, 7)});
    const TerrestrialMultiplex piped(hertz(channel), 8'000'000, Plp::from(1).value());

    const auto refused = air->tune(0, air.alone, piped);
    const auto accepted = air->tune(1, air.alone, piped);
    const auto not_read = air->tune(2, air.alone, piped);
    const auto unpiped = air->tune(0, air.alone, TerrestrialMultiplex(hertz(channel), 8'000'000, std::nullopt, TerrestrialGeneration::second));

    REQUIRE_FALSE(refused.has_value());
    CHECK(refused.error() == TunerError::plp_unsupported);
    CHECK(accepted.has_value());
    REQUIRE_FALSE(not_read.has_value());
    CHECK(not_read.error() == TunerError::plp_unsupported);
    CHECK(unpiped.has_value());
}

TEST_CASE("A frequency with no carrier on it is no signal", "[simulated]")
{
    const auto air = air_of({passport_of(DeliverySystem::dvb_t)}, {carrier_at(channel, 7)});

    const auto carrier = air->tune(0, air.alone, first_generation(channel + 8'000'000));

    REQUIRE_FALSE(carrier.has_value());
    CHECK(carrier.error() == TunerError::no_signal);
}

TEST_CASE("An index past the last device is gone", "[simulated]")
{
    const auto air = air_of({passport_of(DeliverySystem::dvb_t)}, {carrier_at(channel, 7)});

    const auto carrier = air->tune(1, air.alone, first_generation());

    REQUIRE_FALSE(carrier.has_value());
    CHECK(carrier.error() == TunerError::gone);
}

TEST_CASE("Devices sharing a demodulator cannot hold two carriers and can hold one", "[simulated]")
{
    const auto air = air_of({passport_of(DeliverySystem::dvb_t, {47'000'000, 862'000'000}, 1), passport_of(DeliverySystem::dvb_t, {47'000'000, 862'000'000}, 1),
                         passport_of(DeliverySystem::dvb_t, {47'000'000, 862'000'000}, 2)},
        {carrier_at(channel, 7), carrier_at(channel + 8'000'000, 8)});
    REQUIRE(air->tune(0, air.alone, first_generation()).has_value());

    const auto other = air->tune(1, air.alone, first_generation(channel + 8'000'000));
    const auto same = air->tune(1, air.alone, first_generation());
    const auto apart = air->tune(2, air.alone, first_generation(channel + 8'000'000));

    REQUIRE_FALSE(other.has_value());
    CHECK(other.error() == TunerError::busy);
    CHECK(same.has_value());
    CHECK(apart.has_value());
}

TEST_CASE("Releasing a device frees the demodulator it shared", "[simulated]")
{
    const auto air = air_of({passport_of(DeliverySystem::dvb_t, {47'000'000, 862'000'000}, 1), passport_of(DeliverySystem::dvb_t, {47'000'000, 862'000'000}, 1)},
        {carrier_at(channel, 7), carrier_at(channel + 8'000'000, 8)});
    REQUIRE(air->tune(0, air.alone, first_generation()).has_value());

    air->release(0, air.alone);

    CHECK(air->tune(1, air.alone, first_generation(channel + 8'000'000)).has_value());
}

TEST_CASE("A refused tuning leaves the device untuned", "[simulated]")
{
    const auto air = air_of({passport_of(DeliverySystem::dvb_t, {47'000'000, 862'000'000}, 1), passport_of(DeliverySystem::dvb_t, {47'000'000, 862'000'000}, 1)},
        {carrier_at(channel, 7), carrier_at(channel + 8'000'000, 8)});
    REQUIRE(air->tune(0, air.alone, first_generation()).has_value());
    REQUIRE_FALSE(air->tune(0, air.alone, first_generation(channel + 16'000'000)).has_value());

    CHECK(air->tune(1, air.alone, first_generation(channel + 8'000'000)).has_value());
}

TEST_CASE("Two carriers on one frequency are refused", "[simulated]")
{
    const auto made = SimulatedAir::make({passport_of(DeliverySystem::dvb_t)}, {carrier_at(channel, 7), carrier_at(channel, 8)});

    REQUIRE_FALSE(made.has_value());
    CHECK(made.error() == SimulationFault::duplicate_carrier);
}

TEST_CASE("Only the holder gives a device up", "[simulated]")
{
    const auto air = air_of({passport_of(DeliverySystem::dvb_t, {47'000'000, 862'000'000}, 1), passport_of(DeliverySystem::dvb_t, {47'000'000, 862'000'000}, 1)},
        {carrier_at(channel, 7), carrier_at(channel + 8'000'000, 8)});
    REQUIRE(air->tune(0, air.alone, first_generation()).has_value());

    air->release(0, air.another);

    const auto other = air->tune(1, air.another, first_generation(channel + 8'000'000));
    REQUIRE_FALSE(other.has_value());
    CHECK(other.error() == TunerError::busy);
    air->release(0, air.alone);
    CHECK(air->tune(1, air.another, first_generation(channel + 8'000'000)).has_value());
}

TEST_CASE("A refused tuning by another object leaves the holder's carrier held", "[simulated]")
{
    const auto air = air_of({passport_of(DeliverySystem::dvb_t, {47'000'000, 862'000'000}, 1), passport_of(DeliverySystem::dvb_t, {47'000'000, 862'000'000}, 1)},
        {carrier_at(channel, 7), carrier_at(channel + 8'000'000, 8)});
    REQUIRE(air->tune(0, air.alone, first_generation()).has_value());

    REQUIRE_FALSE(air->tune(0, air.another, first_generation(channel + 16'000'000)).has_value());

    const auto other = air->tune(1, air.another, first_generation(channel + 8'000'000));
    REQUIRE_FALSE(other.has_value());
    CHECK(other.error() == TunerError::busy);
}

TEST_CASE("Another object that tunes a device takes it over from its holder", "[simulated]")
{
    const auto air = air_of({passport_of(DeliverySystem::dvb_t, {47'000'000, 862'000'000}, 1), passport_of(DeliverySystem::dvb_t, {47'000'000, 862'000'000}, 1)},
        {carrier_at(channel, 7), carrier_at(channel + 8'000'000, 8)});
    REQUIRE(air->tune(0, air.alone, first_generation()).has_value());
    REQUIRE(air->tune(0, air.another, first_generation()).has_value());

    air->release(0, air.alone);

    const auto other = air->tune(1, air.alone, first_generation(channel + 8'000'000));
    REQUIRE_FALSE(other.has_value());
    CHECK(other.error() == TunerError::busy);
}

TEST_CASE("A bench that does not exclude groups lets tuners of one group hold different carriers", "[simulated]")
{
    const auto air = air_of({passport_of(DeliverySystem::dvb_t, {47'000'000, 862'000'000}, 1), passport_of(DeliverySystem::dvb_t, {47'000'000, 862'000'000}, 1)},
        {carrier_at(channel, 7), carrier_at(channel + 8'000'000, 8)}, SimulatedRules{.groups = TunerGroups::independent});
    REQUIRE(air->tune(0, air.alone, first_generation()).has_value());

    CHECK(air->tune(1, air.another, first_generation(channel + 8'000'000)).has_value());
}

TEST_CASE("The passport of an index past the last device violates a precondition", "[simulated]")
{
    const testing::PreconditionTrap trap;
    const auto air = air_of({passport_of(DeliverySystem::dvb_t)}, {carrier_at(channel, 7)});

    CHECK_NOTHROW(air->passport(air->tuners() - 1));
    CHECK_THROWS_AS(air->passport(air->tuners()), testing::PreconditionViolation);
}

TEST_CASE("A hold on no air violates a precondition", "[simulated]")
{
    const testing::PreconditionTrap trap;

    CHECK_THROWS_AS(adapters::SimulatedHold(nullptr, 0), testing::PreconditionViolation);
}