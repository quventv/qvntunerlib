#include <cstddef>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "application/unavailable_device_probe.hpp"

using namespace qvn::application;

TEST_CASE("An unavailable probe refuses every device with the refusal it was given", "[passport][unavailable]")
{
    const auto refusal = GENERATE(TunerError::failed, TunerError::busy, TunerError::gone);
    const UnavailableDeviceProbe probe(refusal);

    for (const std::size_t ordinal : {std::size_t{0}, std::size_t{255}, std::size_t{4096}}) {
        const auto passport = probe.probe(TunerDevice{"Any device", "", {"DVB-T"}, 0x2040, 0x8268}, ordinal);
        REQUIRE_FALSE(passport.has_value());
        CHECK(passport.error() == refusal);
    }
}

TEST_CASE("An unavailable probe with no refusal named says the tuner failed", "[passport][unavailable]")
{
    const UnavailableDeviceProbe probe;

    const auto passport = probe.probe(TunerDevice{}, 0);

    REQUIRE_FALSE(passport.has_value());
    CHECK(passport.error() == TunerError::failed);
}

TEST_CASE("An unsupported probe says so and refuses every device as failed", "[passport][unavailable]")
{
    const UnsupportedDeviceProbe probe;

    const auto passport = probe.probe(TunerDevice{"Any device", "", {"DVB-T"}, 0x2040, 0x8268}, 3);

    CHECK(probe.support() == PassportSupport::unsupported);
    REQUIRE_FALSE(passport.has_value());
    CHECK(passport.error() == TunerError::failed);
}
