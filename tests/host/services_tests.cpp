#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "application/cached_device_probe.hpp"
#include "application/device_quirks.hpp"
#include "application/silent_diagnostics.hpp"
#include "application/steady_clock.hpp"
#include "domain/service_component.hpp"
#include "delivery/native_api_doubles.hpp"
#include "delivery/served_routes.hpp"
#include "application/teletext_session_fakes.hpp"
#include "../support/precondition_trap.hpp"
#include "host/passport_services.hpp"
#include "host/platform_device_probe.hpp"
#include "host/teletext_services.hpp"

using namespace qvn;
using namespace std::chrono_literals;

namespace {

/// @brief Serves a line-up it was given.
class FixedLineup final : public application::LineupSource {
public:
    explicit FixedLineup(std::vector<application::NumberedService> services) : services_(std::move(services)) {}
    [[nodiscard]] std::vector<application::NumberedService> services() const override { return services_; }
    [[nodiscard]] application::LineupOrigin origin() const override { return application::LineupOrigin::scanned; }

private:
    std::vector<application::NumberedService> services_;
};

application::NumberedService with_teletext(std::uint32_t number, std::uint16_t pid)
{
    application::ScannedService service{1, 2, domain::ServiceId(static_cast<std::uint16_t>(number)), std::nullopt, "service"};
    service.details.components = std::vector<std::shared_ptr<const domain::ServiceComponent>>{
        std::make_shared<const domain::TeletextComponent>(pid, "deu", domain::TeletextPurpose::initial, 100)};
    return application::NumberedService{std::move(service), number};
}

application::NumberedService without_teletext(std::uint32_t number)
{
    application::ScannedService service{1, 2, domain::ServiceId(static_cast<std::uint16_t>(number)), std::nullopt, "service"};
    service.details.components = std::vector<std::shared_ptr<const domain::ServiceComponent>>{};
    return application::NumberedService{std::move(service), number};
}

host::TeletextServices::Parts parts_of(testing::ScriptedStreams& streams, const FixedLineup& lineup, const application::SteadyClock& steady)
{
    return {streams, lineup, steady, std::make_shared<application::SilentDiagnostics>()};
}

} // namespace

TEST_CASE("The teletext services serve the channels of the line-up that carry teletext", "[host][services][teletext]")
{
    testing::ScriptedStreams streams;
    const FixedLineup lineup({with_teletext(7, testing::teletext_pid), without_teletext(8)});
    const application::SystemSteadyClock steady;
    host::TeletextServices services(parts_of(streams, lineup, steady), host::TeletextServices::Options{testing::limits(), {}});
    auto groups = services.routes();
    REQUIRE(groups.size() == 1U);
    testing::Served served(*groups.front());

    const auto carried = served.get("/api/v1/channels/7/teletext");
    const auto bare = served.get("/api/v1/channels/8/teletext");
    const auto unknown = served.get("/api/v1/channels/9/teletext");
    const auto invalid = served.get("/api/v1/channels/abc/teletext");

    REQUIRE(carried);
    CHECK(carried->status == 200);
    REQUIRE(bare);
    CHECK(bare->status == 404);
    CHECK(bare->body == R"({"code":"teletext.absent"})");
    REQUIRE(unknown);
    CHECK(unknown->status == 404);
    REQUIRE(invalid);
    CHECK(invalid->status == 400);
    CHECK(invalid->body == R"({"code":"channel.invalid"})");
    CHECK(streams.opens == 1);
}

TEST_CASE("The teletext services need a diagnostics port", "[host][services][teletext]")
{
    const qvn::testing::PreconditionTrap trap;
    testing::ScriptedStreams streams;
    const FixedLineup lineup({});
    const application::SystemSteadyClock steady;
    auto no_port = parts_of(streams, lineup, steady);
    no_port.diagnostics = nullptr;

    CHECK_THROWS_AS(host::TeletextServices(no_port), qvn::testing::PreconditionViolation);
}

TEST_CASE("The passport services wrap the probe of the platform in the quirks only when the host has a table", "[host][services][passport]")
{
    testing::SettableDevices devices;
    devices.present = {{"Any device", "", {"DVB-T"}}};
    const auto port = std::make_shared<application::SilentDiagnostics>();
    const application::SystemSteadyClock steady;
    auto table = std::make_shared<application::DeviceQuirkTable>();
    REQUIRE(table->add(application::DeviceQuirk{0x2040, 0x8268, {application::DeliverySystem::dvb_c}}).has_value());

    host::PassportServices plain({devices, steady, port}, host::PassportServices::Options{"no-such-socket", 50ms, nullptr});
    host::PassportServices quirked({devices, steady, port}, host::PassportServices::Options{"no-such-socket", 50ms, table});

    const auto& plain_cache = dynamic_cast<const application::CachedDeviceProbe&>(plain.probe());
    const auto& quirked_cache = dynamic_cast<const application::CachedDeviceProbe&>(quirked.probe());
    CHECK(dynamic_cast<const application::QuirkedDeviceProbe*>(&plain_cache.inner()) == nullptr);
    CHECK(dynamic_cast<const application::QuirkedDeviceProbe*>(&quirked_cache.inner()) != nullptr);
    CHECK(quirked.probe().support() == plain.probe().support());
}

TEST_CASE("The passport services serve the device route and answer by what the platform reads", "[host][services][passport]")
{
    testing::SettableDevices devices;
    devices.present = {{"Any device", "", {"DVB-T"}}};
    const application::SystemSteadyClock steady;
    host::PassportServices services({devices, steady, std::make_shared<application::SilentDiagnostics>()},
        host::PassportServices::Options{"no-such-socket", 50ms, nullptr});
    auto groups = services.routes();
    REQUIRE(groups.size() == 1U);
    testing::Served served(*groups.front());

    const auto past = served.get("/api/v1/devices/5/capabilities");

    REQUIRE(past);
#if defined(QVN_PROBE_LEAF_LINUX) || defined(QVN_PROBE_LEAF_WINDOWS) || defined(QVN_PROBE_LEAF_MACOS)
    CHECK(past->status == 404);
#else
    CHECK(past->status == 501);
#endif
}

TEST_CASE("A wait nobody gave is the default lock wait and never zero", "[host][services][passport]")
{
    CHECK(host::PassportServices::Options{}.wait == application::default_lock_wait);
    CHECK(host::PassportServices::Options{}.lifetime == application::CachedDeviceProbe::default_lifetime);
    CHECK(host::DeviceProbeRequest{}.wait == application::default_lock_wait);
    CHECK(application::default_lock_wait > 0ms);
    CHECK(application::default_lock_wait.count() <= application::maximum_lock_wait_ms);
}

TEST_CASE("The passport services need a diagnostics port", "[host][services][passport]")
{
    const qvn::testing::PreconditionTrap trap;
    testing::SettableDevices devices;
    const application::SystemSteadyClock steady;

    CHECK_THROWS_AS(host::PassportServices({devices, steady, nullptr}, host::PassportServices::Options{"", 0ms, nullptr}), qvn::testing::PreconditionViolation);
}