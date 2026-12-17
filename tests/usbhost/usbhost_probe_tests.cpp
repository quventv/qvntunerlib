#include <chrono>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include <catch2/catch_test_macros.hpp>

#include "../support/present.hpp"
#include "../support/recording_diagnostics.hpp"
#include "../support/scratch_path.hpp"
#include "adapters/usbhost/usbhost_probe.hpp"
#include "adapters/usbhost/usbhost_session.hpp"
#include "fake_bridge.hpp"

using namespace qvn;
using namespace std::chrono_literals;

namespace {

/// @brief What the bridge says when a control connection opens.
constexpr std::string_view greeting = "{\"ok\":true,\"protocol\":3,\"server\":\"qvnusbdvb\"}\n";

/// @brief The platform this test runs on.
#if defined(_WIN32)
constexpr auto expected_platform = application::PassportPlatform::windows;
#elif defined(__APPLE__)
constexpr auto expected_platform = application::PassportPlatform::macos;
#else
constexpr auto expected_platform = application::PassportPlatform::linux_dvb;
#endif

/// @brief An answer to `info` that states every capability.
constexpr std::string_view full_info =
    "{\"id\":1,\"ok\":true,\"name\":\"Silicon Labs Si2168\",\"delivery_systems\":[\"DVBT\",\"DVBT2\",\"DVBC\",\"ISDBT\"],\"state\":\"idle\","
    "\"capabilities\":{\"usb\":{\"vendor\":\"0fe9\",\"product\":\"00a1\"},\"driver\":\"si2168\","
    "\"frequency_hz\":{\"min\":48000000,\"max\":870000000},\"symbol_rate\":{\"min\":1000000,\"max\":7200000},"
    "\"multiple_plp\":true,\"fec_auto\":false}}\n";

/// @brief Serves one control connection that is greeted and answers `info` with a line.
/// @param peer The bridge to run.
/// @param reply The answer to the `info` request.
void answer_info(testing::FakeBridge& peer, std::string reply)
{
    peer.run([reply = std::move(reply)](testing::FakeBridge& fake) {
        const auto control = fake.accept();
        static_cast<void>(fake.line(control));
        fake.send(control, greeting);
        static_cast<void>(fake.line(control));
        fake.send(control, reply);
        fake.close(control);
    });
}

/// @brief Probes a device through a scripted bridge.
/// @param peer The bridge.
/// @param diagnostics Where the probe reports.
/// @return The passport of the device.
std::expected<application::DevicePassport, application::TunerError> probe_of(const testing::FakeBridge& peer, application::Diagnostics& diagnostics)
{
    const adapters::UsbHostProbe probe(peer.path(), 500ms, diagnostics);
    return probe.probe(application::TunerDevice{"Si2168", "", {}}, 2);
}

} // namespace

TEST_CASE("The probe of a bridge reads the identity, the systems and the limits the bridge states", "[usbhost][probe]")
{
    testing::FakeBridge peer;
    REQUIRE(peer.listening());
    answer_info(peer, std::string(full_info));
    testing::RecordingDiagnostics diagnostics;

    const auto passport = probe_of(peer, diagnostics);
    peer.join();

    REQUIRE(passport);
    CHECK(passport->platform == expected_platform);
    CHECK(passport->device.ordinal == 2);
    CHECK(passport->device.vendor_id == std::optional<std::uint16_t>(0x0FE9));
    CHECK(passport->device.product_id == std::optional<std::uint16_t>(0x00A1));
    CHECK(qvn::testing::present(passport->device.driver.name) == application::DeviceText("si2168"));
    REQUIRE(passport->systems.size() == 3);
    CHECK(passport->systems[0].system == application::DeliverySystem::dvb_t);
    CHECK(passport->systems[1].system == application::DeliverySystem::dvb_t2);
    CHECK(passport->systems[2].system == application::DeliverySystem::dvb_c);
    for (const auto& each : passport->systems) {
        CHECK(each.frequency_hertz == std::optional<application::ValueRange>(application::ValueRange{48'000'000, 870'000'000}));
        CHECK(each.features.fec_auto == std::optional<bool>(false));
    }
    CHECK_FALSE(passport->systems[0].symbol_rate);
    CHECK_FALSE(passport->systems[0].features.multiple_plp);
    CHECK_FALSE(passport->systems[1].symbol_rate);
    CHECK(passport->systems[1].features.multiple_plp == std::optional<bool>(true));
    CHECK(passport->systems[2].symbol_rate == std::optional<application::ValueRange>(application::ValueRange{1'000'000, 7'200'000}));
    CHECK_FALSE(passport->systems[2].features.multiple_plp);
    CHECK(passport->measures.empty());
    CHECK_FALSE(passport->tuner_group);
    CHECK_FALSE(passport->trial);
    REQUIRE(passport->steps.size() == 4);
    CHECK(passport->steps[0] == application::ProbeStep{application::ProbeStepKind::open, application::ProbeResult::ok, std::nullopt});
    CHECK(passport->steps[2] == application::ProbeStep{application::ProbeStepKind::delivery_systems, application::ProbeResult::ok, std::nullopt});
    CHECK(passport->steps[3] == application::ProbeStep{application::ProbeStepKind::statistics, application::ProbeResult::skipped, std::nullopt});
}

TEST_CASE("A name and a driver the bridge states leave the machine without a serial number or a folder", "[usbhost][probe]")
{
    testing::FakeBridge peer;
    REQUIRE(peer.listening());
    answer_info(peer, "{\"id\":1,\"ok\":true,\"name\":\"Silicon Labs Si2168 SN1234567890\",\"delivery_systems\":[\"DVBT\"],\"state\":\"idle\","
                      "\"capabilities\":{\"driver\":\"si2168 /Users/someone/driver\"}}\n");
    testing::RecordingDiagnostics diagnostics;

    const auto passport = probe_of(peer, diagnostics);
    peer.join();

    REQUIRE(passport);
    CHECK(passport->device.model.view().find("1234567") == std::string_view::npos);
    REQUIRE(passport->device.driver.name.has_value());
    const auto driver = qvn::testing::present(passport->device.driver.name).view();
    CHECK(driver.find_first_of("/\\") == std::string_view::npos);
    CHECK(driver.find("someone") == std::string_view::npos);
}

TEST_CASE("A bridge that states no capabilities gives a passport with the systems and nothing else", "[usbhost][probe]")
{
    testing::FakeBridge peer;
    REQUIRE(peer.listening());
    answer_info(peer, "{\"id\":1,\"ok\":true,\"name\":\"Demodulator\",\"delivery_systems\":[\"DVBT\"],\"state\":\"idle\"}\n");
    testing::RecordingDiagnostics diagnostics;

    const auto passport = probe_of(peer, diagnostics);
    peer.join();

    REQUIRE(passport);
    CHECK_FALSE(passport->device.vendor_id);
    CHECK_FALSE(passport->device.product_id);
    CHECK_FALSE(passport->device.driver.name);
    REQUIRE(passport->systems.size() == 1);
    CHECK_FALSE(passport->systems[0].frequency_hertz);
    CHECK_FALSE(passport->systems[0].features.fec_auto);
}

TEST_CASE("Each malformed capability is left out and the others are still read", "[usbhost][probe]")
{
    testing::FakeBridge peer;
    REQUIRE(peer.listening());
    answer_info(peer,
        "{\"id\":1,\"ok\":true,\"name\":\"Demodulator\",\"delivery_systems\":[\"DVBC\"],\"state\":\"idle\","
        "\"capabilities\":{\"usb\":{\"vendor\":\"0fe90\",\"product\":\"zz\"},\"driver\":7,"
        "\"frequency_hz\":{\"min\":900,\"max\":100},\"symbol_rate\":{\"min\":1000000},\"multiple_plp\":\"yes\",\"fec_auto\":true}}\n");
    testing::RecordingDiagnostics diagnostics;

    const auto passport = probe_of(peer, diagnostics);
    peer.join();

    REQUIRE(passport);
    CHECK_FALSE(passport->device.vendor_id);
    CHECK_FALSE(passport->device.product_id);
    CHECK_FALSE(passport->device.driver.name);
    REQUIRE(passport->systems.size() == 1);
    CHECK_FALSE(passport->systems[0].frequency_hertz);
    CHECK_FALSE(passport->systems[0].symbol_rate);
    CHECK(passport->systems[0].features.fec_auto == std::optional<bool>(true));
}

TEST_CASE("A tuner another client uses is probed from the refusal the bridge gives, without capabilities", "[usbhost][probe]")
{
    testing::FakeBridge peer;
    REQUIRE(peer.listening());
    peer.run([](testing::FakeBridge& fake) {
        const auto turned_away = fake.accept();
        static_cast<void>(fake.line(turned_away));
        fake.send(turned_away, "{\"ok\":false,\"protocol\":3,\"error\":\"control.busy\",\"name\":\"Demodulator\",\"delivery_systems\":[\"DVBT2\"]}\n");
        fake.close(turned_away);
    });
    testing::RecordingDiagnostics diagnostics;

    const auto passport = probe_of(peer, diagnostics);
    peer.join();

    REQUIRE(passport);
    REQUIRE(passport->systems.size() == 1);
    CHECK(passport->systems[0].system == application::DeliverySystem::dvb_t2);
    CHECK_FALSE(passport->systems[0].frequency_hertz);
    CHECK_FALSE(passport->device.vendor_id);
}

TEST_CASE("A bridge of another protocol version, an absent one and a removed device are not probed", "[usbhost][probe]")
{
    testing::RecordingDiagnostics diagnostics;
    {
        testing::FakeBridge peer;
        REQUIRE(peer.listening());
        peer.run([](testing::FakeBridge& fake) {
            const auto control = fake.accept();
            static_cast<void>(fake.line(control));
            fake.send(control, "{\"ok\":false,\"protocol\":2,\"error\":\"protocol.unsupported\"}\n");
            fake.close(control);
        });
        const auto old_bridge = probe_of(peer, diagnostics);
        peer.join();
        REQUIRE_FALSE(old_bridge);
        CHECK(old_bridge.error() == application::TunerError::failed);
    }
    {
        const qvn::testing::ScratchPath nothing("qvn-no-probe-bridge", ".sock");
        const adapters::UsbHostProbe absent(nothing.path().string(), 10ms, diagnostics);
        const auto passport = absent.probe(application::TunerDevice{"x", "", {}}, 0);
        REQUIRE_FALSE(passport);
        CHECK(passport.error() == application::TunerError::gone);
    }
    {
        testing::FakeBridge peer;
        REQUIRE(peer.listening());
        answer_info(peer, "{\"id\":1,\"ok\":true,\"name\":\"Demodulator\",\"delivery_systems\":[\"DVBT\"],\"state\":\"removed\"}\n");
        const auto removed = probe_of(peer, diagnostics);
        peer.join();
        REQUIRE_FALSE(removed);
        CHECK(removed.error() == application::TunerError::gone);
    }
}

TEST_CASE("The inventory entry of a bridge carries the USB identifiers the bridge states, and none it does not", "[usbhost][inventory]")
{
    testing::FakeBridge stating;
    testing::FakeBridge silent;
    REQUIRE(stating.listening());
    REQUIRE(silent.listening());
    answer_info(stating, std::string(full_info));
    answer_info(silent, "{\"id\":1,\"ok\":true,\"name\":\"Silicon Labs Si2168\",\"delivery_systems\":[\"DVBT\"],\"state\":\"idle\"}\n");
    testing::RecordingDiagnostics diagnostics;

    const auto stated = adapters::UsbHostSession(stating.path(), 0, 500ms, diagnostics).device();
    const auto unstated = adapters::UsbHostSession(silent.path(), 0, 500ms, diagnostics).device();
    stating.join();
    silent.join();

    const auto& with_identifiers = qvn::testing::present(qvn::testing::present(stated));
    CHECK(with_identifiers.vendor_id == std::optional<std::uint16_t>(0x0FE9));
    CHECK(with_identifiers.product_id == std::optional<std::uint16_t>(0x00A1));
    const auto& without_identifiers = qvn::testing::present(qvn::testing::present(unstated));
    CHECK_FALSE(without_identifiers.vendor_id);
    CHECK_FALSE(without_identifiers.product_id);
}
