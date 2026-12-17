#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include <catch2/catch_test_macros.hpp>

#include "../support/discard.hpp"
#include "../support/manual_steady_clock.hpp"
#include "host/owned_cached_probe.hpp"

using namespace qvn;
using namespace std::chrono_literals;

namespace {

/// @brief Makes the passport of a device.
/// @param ordinal The position of the device.
/// @return The passport.
application::DevicePassport passport_of(std::size_t ordinal)
{
    return application::DevicePassport{.platform = application::PassportPlatform::windows,
        .device = {.ordinal = ordinal, .vendor_id = std::nullopt, .product_id = std::nullopt, .model = application::DeviceText(std::string("Any device")),
            .driver = application::DriverIdentity{}},
        .systems = {}, .measures = {}, .tuner_group = std::nullopt, .steps = {{application::ProbeStepKind::topology, application::ProbeResult::ok, std::nullopt}},
        .notices = {}, .trial = std::nullopt};
}

/// @brief Counts the reads and says what the platform says about passports.
class CountingProbe final : public application::DeviceCapabilityProbe {
public:
    /// @inheritdoc
    [[nodiscard]] application::PassportSupport support() const noexcept override { return application::PassportSupport::unsupported; }

    /// @inheritdoc
    [[nodiscard]] std::expected<application::DevicePassport, application::TunerError> probe(const application::TunerDevice&, std::size_t ordinal) const override
    {
        ++reads;
        return passport_of(ordinal);
    }

    /// @brief How many passports were read.
    mutable std::size_t reads = 0;
};

} // namespace

TEST_CASE("The owned cache keeps what the probe it owns read until the lifetime ends", "[host][probe][cache]")
{
    const auto clock = std::make_shared<testing::ManualSteadyClock>();
    auto inner = std::make_unique<CountingProbe>();
    const CountingProbe& counted = *inner;
    const host::OwnedCachedProbe probe(std::move(inner), clock, 1000ms);
    const application::TunerDevice device{"Tuner", "usb", {"DVB-T"}, std::uint16_t{0x2040}, std::uint16_t{0x8268}};

    testing::discard(probe.probe(device, 0));
    testing::discard(probe.probe(device, 0));
    CHECK(counted.reads == 1);
    clock->advance(1000ms);
    testing::discard(probe.probe(device, 0));

    CHECK(counted.reads == 2);
}

TEST_CASE("The owned cache says what the probe it owns says about passports", "[host][probe][cache]")
{
    const host::OwnedCachedProbe probe(std::make_unique<CountingProbe>(), std::make_shared<testing::ManualSteadyClock>(), 1000ms);

    CHECK(probe.support() == application::PassportSupport::unsupported);
}