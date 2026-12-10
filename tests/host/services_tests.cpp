#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "application/device_quirks.hpp"
#include "application/silent_diagnostics.hpp"
#include "application/steady_clock.hpp"
#include "domain/service_component.hpp"
#include "delivery/native_api_doubles.hpp"
#include "delivery/served_routes.hpp"
#include "application/teletext_session_fakes.hpp"
#include "host/passport_services.hpp"
#include "host/teletext_services.hpp"

#include <spdlog/sinks/null_sink.h>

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
    return {streams, lineup, steady, std::make_shared<application::SilentDiagnostics>(),
        std::make_shared<spdlog::logger>("teletext", std::make_shared<spdlog::sinks::null_sink_mt>())};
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

TEST_CASE("The teletext services refuse a missing diagnostics port or logger", "[host][services][teletext]")
{
    testing::ScriptedStreams streams;
    const FixedLineup lineup({});
    const application::SystemSteadyClock steady;
    auto no_port = parts_of(streams, lineup, steady);
    no_port.diagnostics = nullptr;
    auto no_log = parts_of(streams, lineup, steady);
    no_log.log = nullptr;

    CHECK_THROWS_AS(host::TeletextServices(no_port), std::invalid_argument);
    CHECK_THROWS_AS(host::TeletextServices(no_log), std::invalid_argument);
}

TEST_CASE("The passport services wrap the probe of the platform in the quirks only when the host has a table", "[host][services][passport]")
{
    testing::SettableDevices devices;
    devices.present = {{"Any device", "", {"DVB-T"}}};
    const auto port = std::make_shared<application::SilentDiagnostics>();
    auto table = std::make_shared<application::DeviceQuirkTable>();
    REQUIRE(table->add(application::DeviceQuirk{0x2040, 0x8268, {application::DeliverySystem::dvb_c}}).has_value());

    host::PassportServices plain({devices, port}, host::PassportServices::Options{"no-such-socket", 50ms, nullptr});
    host::PassportServices quirked({devices, port}, host::PassportServices::Options{"no-such-socket", 50ms, table});

    CHECK(dynamic_cast<const application::QuirkedDeviceProbe*>(&plain.probe()) == nullptr);
    CHECK(dynamic_cast<const application::QuirkedDeviceProbe*>(&quirked.probe()) != nullptr);
    CHECK(quirked.probe().support() == plain.probe().support());
}

TEST_CASE("The passport services serve the device route and answer by what the platform reads", "[host][services][passport]")
{
    testing::SettableDevices devices;
    devices.present = {{"Any device", "", {"DVB-T"}}};
    host::PassportServices services({devices, std::make_shared<application::SilentDiagnostics>()},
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

TEST_CASE("The passport services refuse a missing diagnostics port", "[host][services][passport]")
{
    testing::SettableDevices devices;

    CHECK_THROWS_AS(host::PassportServices({devices, nullptr}, host::PassportServices::Options{"", 0ms, nullptr}), std::invalid_argument);
}