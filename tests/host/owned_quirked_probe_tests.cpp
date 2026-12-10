#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <expected>
#include <memory>
#include <utility>

#include "application/device_quirks.hpp"
#include "device_passport_fixtures.hpp"
#include "host/owned_quirked_probe.hpp"
#include "host/platform_device_probe.hpp"

using namespace qvn;

namespace {

/// @brief Answers the same passport for every device, and tells whether the platform reads passports.
class FixedProbe final : public application::DeviceCapabilityProbe {
public:
    FixedProbe(application::DevicePassport passport, application::PassportSupport support) : passport_(std::move(passport)), support_(support) {}
    [[nodiscard]] application::PassportSupport support() const noexcept override { return support_; }
    [[nodiscard]] std::expected<application::DevicePassport, application::TunerError> probe(const application::TunerDevice&, std::size_t) const override
    {
        return passport_;
    }

private:
    application::DevicePassport passport_;
    application::PassportSupport support_;
};

application::DeviceQuirkTable quirk_of(application::DeliverySystem system)
{
    application::DeviceQuirkTable table;
    REQUIRE(table.add(application::DeviceQuirk{0x2040, 0x8268, {system}}).has_value());
    return table;
}

const application::TunerDevice quirked_device{"Tuner", "usb", {"DVB-T"}, std::uint16_t{0x2040}, std::uint16_t{0x8268}};
const application::TunerDevice other_device{"Tuner", "usb", {"DVB-T"}, std::uint16_t{0x2040}, std::uint16_t{0x0001}};

} // namespace

TEST_CASE("The owned probe removes the systems a quirk names from the passport the platform read", "[host][probe][quirks]")
{
    const host::OwnedQuirkedProbe probe(std::make_unique<FixedProbe>(testing::full_passport(), application::PassportSupport::read),
        quirk_of(application::DeliverySystem::dvb_t2));

    const auto read = probe.probe(quirked_device, 0);

    REQUIRE(read.has_value());
    CHECK(std::ranges::none_of(read->systems, [](const auto& system) { return system.system == application::DeliverySystem::dvb_t2; }));
    CHECK(std::ranges::find(read->notices, application::PassportNotice::quirk_applied) != read->notices.end());
}

TEST_CASE("The owned probe leaves the passport of a device the table does not name as it was read", "[host][probe][quirks]")
{
    const auto passport = testing::full_passport();
    const host::OwnedQuirkedProbe probe(std::make_unique<FixedProbe>(passport, application::PassportSupport::read), quirk_of(application::DeliverySystem::dvb_t2));

    const auto read = probe.probe(other_device, 0);

    REQUIRE(read.has_value());
    CHECK(read->systems.size() == passport.systems.size());
    CHECK(std::ranges::find(read->notices, application::PassportNotice::quirk_applied) == read->notices.end());
}

TEST_CASE("The owned probe says what the platform says about reading passports", "[host][probe][quirks]")
{
    const host::OwnedQuirkedProbe reading(std::make_unique<FixedProbe>(testing::bare_passport(), application::PassportSupport::read), {});
    const host::OwnedQuirkedProbe none(std::make_unique<FixedProbe>(testing::bare_passport(), application::PassportSupport::unsupported), {});

    CHECK(reading.support() == application::PassportSupport::read);
    CHECK(none.support() == application::PassportSupport::unsupported);
}

TEST_CASE("A wait nobody gave is the default lock wait and never zero", "[host][probe]")
{
    CHECK(host::DeviceProbeRequest{}.wait == application::default_lock_wait);
    CHECK(application::default_lock_wait > std::chrono::milliseconds(0));
    CHECK(application::default_lock_wait.count() <= application::maximum_lock_wait_ms);
}