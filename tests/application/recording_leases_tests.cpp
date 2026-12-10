#include <catch2/catch_test_macros.hpp>

#include "application/recording_leases.hpp"

using namespace qvn::application;

TEST_CASE("A host without recording leases refuses every recording operation", "[application][recording]")
{
    DisabledRecordingLeases leases;
    CHECK_FALSE(leases.available());
    const auto taken = leases.take(7);
    REQUIRE_FALSE(taken.has_value());
    CHECK(taken.error() == ChannelOpenError::recording_disabled);
    const auto released = leases.release("a lease of another host");
    REQUIRE_FALSE(released.has_value());
    CHECK(released.error() == ChannelOpenError::lease_unknown);
    CHECK(leases.list().empty());
    const auto opened = leases.open(7, "a lease of another host");
    REQUIRE_FALSE(opened.has_value());
    CHECK(opened.error() == ChannelOpenError::lease_unknown);
}

TEST_CASE("A host without recording leases refuses the same way whatever it is asked", "[application][recording]")
{
    DisabledRecordingLeases leases;
    for (const std::uint32_t channel : {0U, 1U, 999U, 0xFFFFFFFFU}) {
        CHECK(leases.take(channel).error() == ChannelOpenError::recording_disabled);
        CHECK(leases.open(channel, "").error() == ChannelOpenError::lease_unknown);
    }
    CHECK(leases.release("").error() == ChannelOpenError::lease_unknown);
    CHECK(leases.list().empty());
}
