#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstddef>
#include <expected>
#include <optional>
#include <string>

#include "../support/discard.hpp"
#include "../support/manual_steady_clock.hpp"
#include "application/cached_device_probe.hpp"

using namespace qvn::application;
using namespace std::chrono_literals;

namespace {

/// @brief Makes the passport the probe answers with.
/// @param ordinal The ordinal of the device.
/// @param result The result of the topology step.
/// @param platform The platform that read it.
/// @param statistics The result of the statistics step.
/// @return The passport.
DevicePassport passport_of(std::size_t ordinal, ProbeResult result = ProbeResult::ok, PassportPlatform platform = PassportPlatform::windows,
    ProbeResult statistics = ProbeResult::ok)
{
    return DevicePassport{.platform = platform,
        .device = {.ordinal = ordinal, .vendor_id = std::nullopt, .product_id = std::nullopt, .model = DeviceText(std::string("Any device")), .driver = DriverIdentity{}},
        .systems = {}, .measures = {}, .tuner_group = std::nullopt, .steps = {{ProbeStepKind::topology, result, std::nullopt}, {ProbeStepKind::statistics, statistics, std::nullopt}}, .notices = {},
        .trial = std::nullopt};
}

/// @brief Counts the reads and answers what it was told to.
class CountingProbe final : public DeviceCapabilityProbe {
public:
    /// @inheritdoc
    [[nodiscard]] PassportSupport support() const noexcept override { return support_; }

    /// @inheritdoc
    [[nodiscard]] std::expected<DevicePassport, TunerError> probe(const TunerDevice&, std::size_t ordinal) const override
    {
        ++reads;
        if (refusal.has_value()) { return std::unexpected(*refusal); }
        return passport_of(ordinal, step, platform, statistics);
    }

    /// @brief The reads made.
    mutable std::size_t reads = 0;
    /// @brief The refusal to answer with, or none.
    std::optional<TunerError> refusal;
    /// @brief The result of the topology step.
    ProbeResult step = ProbeResult::ok;
    /// @brief The platform that read the passport.
    PassportPlatform platform = PassportPlatform::windows;
    /// @brief The result of the statistics step.
    ProbeResult statistics = ProbeResult::ok;
    /// @brief What the probe says of passports.
    PassportSupport support_ = PassportSupport::read;
};

/// @brief Makes a device of a name.
/// @param name The name.
/// @return The device.
TunerDevice device_named(const std::string& name)
{
    return TunerDevice{name, "", {"DVB-T"}, 0x2040, 0x8268};
}

} // namespace

TEST_CASE("A passport read once is served again without reading the machine", "[passport][cache]")
{
    qvn::testing::ManualSteadyClock clock;
    const CountingProbe inner{};
    const CachedDeviceProbe cached(inner, clock, CachedDeviceProbe::default_lifetime);

    const auto first = cached.probe(device_named("A"), 0);
    clock.advance(5min);
    const auto second = cached.probe(device_named("A"), 0);

    REQUIRE(first.has_value());
    REQUIRE(second.has_value());
    CHECK(*first == *second);
    CHECK(inner.reads == 1);
}

TEST_CASE("A passport is read again once its lifetime has passed", "[passport][cache]")
{
    qvn::testing::ManualSteadyClock clock;
    const CountingProbe inner{};
    const CachedDeviceProbe cached(inner, clock, 1000ms);

    qvn::testing::discard(cached.probe(device_named("A"), 0));
    clock.advance(999ms);
    qvn::testing::discard(cached.probe(device_named("A"), 0));
    CHECK(inner.reads == 1);
    clock.advance(1ms);
    qvn::testing::discard(cached.probe(device_named("A"), 0));

    CHECK(inner.reads == 2);
}

TEST_CASE("A different device at the same ordinal is read again", "[passport][cache]")
{
    const qvn::testing::ManualSteadyClock clock;
    const CountingProbe inner{};
    const CachedDeviceProbe cached(inner, clock, CachedDeviceProbe::default_lifetime);

    qvn::testing::discard(cached.probe(device_named("A"), 0));
    qvn::testing::discard(cached.probe(device_named("B"), 0));
    qvn::testing::discard(cached.probe(device_named("B"), 0));

    CHECK(inner.reads == 2);
}

TEST_CASE("Each ordinal keeps its own passport", "[passport][cache]")
{
    const qvn::testing::ManualSteadyClock clock;
    const CountingProbe inner{};
    const CachedDeviceProbe cached(inner, clock, CachedDeviceProbe::default_lifetime);

    const auto zero = cached.probe(device_named("A"), 0);
    const auto one = cached.probe(device_named("A"), 1);
    const auto again = cached.probe(device_named("A"), 0);

    REQUIRE(zero.has_value());
    REQUIRE(one.has_value());
    REQUIRE(again.has_value());
    CHECK(zero->device.ordinal == 0);
    CHECK(one->device.ordinal == 1);
    CHECK(again->device.ordinal == 0);
    CHECK(inner.reads == 2);
}

TEST_CASE("A refusal is never kept", "[passport][cache]")
{
    const qvn::testing::ManualSteadyClock clock;
    CountingProbe inner;
    inner.refusal = TunerError::busy;
    const CachedDeviceProbe cached(inner, clock, CachedDeviceProbe::default_lifetime);

    const auto refused = cached.probe(device_named("A"), 0);
    inner.refusal.reset();
    const auto read = cached.probe(device_named("A"), 0);
    qvn::testing::discard(cached.probe(device_named("A"), 0));

    REQUIRE_FALSE(refused.has_value());
    CHECK(refused.error() == TunerError::busy);
    CHECK(read.has_value());
    CHECK(inner.reads == 2);
}

TEST_CASE("A passport with a failed step is never kept", "[passport][cache]")
{
    const qvn::testing::ManualSteadyClock clock;
    CountingProbe inner;
    inner.step = ProbeResult::failed;
    const CachedDeviceProbe cached(inner, clock, CachedDeviceProbe::default_lifetime);

    qvn::testing::discard(cached.probe(device_named("A"), 0));
    inner.step = ProbeResult::ok;
    qvn::testing::discard(cached.probe(device_named("A"), 0));
    qvn::testing::discard(cached.probe(device_named("A"), 0));

    CHECK(inner.reads == 2);
}

TEST_CASE("A Linux passport that offers no statistic yet is read again, as the frontend states them only after a lock", "[passport][cache]")
{
    const qvn::testing::ManualSteadyClock clock;
    CountingProbe inner;
    inner.platform = PassportPlatform::linux_dvb;
    inner.statistics = ProbeResult::unsupported;
    const CachedDeviceProbe cached(inner, clock, CachedDeviceProbe::default_lifetime);

    qvn::testing::discard(cached.probe(device_named("A"), 0));
    inner.statistics = ProbeResult::ok;
    qvn::testing::discard(cached.probe(device_named("A"), 0));
    qvn::testing::discard(cached.probe(device_named("A"), 0));

    CHECK(inner.reads == 2);
}

TEST_CASE("A passport without statistics is kept where the platform declares them for the model", "[passport][cache]")
{
    const qvn::testing::ManualSteadyClock clock;
    CountingProbe inner;
    inner.statistics = ProbeResult::unsupported;
    const CachedDeviceProbe cached(inner, clock, CachedDeviceProbe::default_lifetime);

    qvn::testing::discard(cached.probe(device_named("A"), 0));
    qvn::testing::discard(cached.probe(device_named("A"), 0));

    CHECK(inner.reads == 1);
}

TEST_CASE("A lifetime of zero or less keeps nothing", "[passport][cache]")
{
    const qvn::testing::ManualSteadyClock clock;
    const CountingProbe inner{};
    const CachedDeviceProbe none(inner, clock, 0ms);
    const CachedDeviceProbe negative(inner, clock, -5ms);

    qvn::testing::discard(none.probe(device_named("A"), 0));
    qvn::testing::discard(none.probe(device_named("A"), 0));
    qvn::testing::discard(negative.probe(device_named("A"), 0));
    qvn::testing::discard(negative.probe(device_named("A"), 0));

    CHECK(inner.reads == 4);
}

TEST_CASE("The cache holds at most the ordinals it was built for and still answers the others", "[passport][cache]")
{
    const qvn::testing::ManualSteadyClock clock;
    const CountingProbe inner{};
    const CachedDeviceProbe cached(inner, clock, CachedDeviceProbe::default_lifetime);

    for (std::size_t ordinal = 0; ordinal <= CachedDeviceProbe::max_entries; ++ordinal) { qvn::testing::discard(cached.probe(device_named("A"), ordinal)); }
    const std::size_t read_so_far = inner.reads;
    qvn::testing::discard(cached.probe(device_named("A"), 0));
    CHECK(inner.reads == read_so_far);
    const auto beyond = cached.probe(device_named("A"), CachedDeviceProbe::max_entries);

    CHECK(beyond.has_value());
    CHECK(inner.reads == read_so_far + 1);
}

TEST_CASE("The cache says what the wrapped probe says about passports and shows the probe", "[passport][cache]")
{
    const qvn::testing::ManualSteadyClock clock;
    CountingProbe inner;
    inner.support_ = PassportSupport::unsupported;
    const CachedDeviceProbe cached(inner, clock, CachedDeviceProbe::default_lifetime);

    CHECK(cached.support() == PassportSupport::unsupported);
    CHECK(&cached.inner() == &inner);
}
