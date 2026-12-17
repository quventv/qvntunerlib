#include <algorithm>
#include <cstddef>
#include <expected>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "../support/present.hpp"
#include "../support/recording_diagnostics.hpp"
#include "application/topology_passport_probe.hpp"

using namespace qvn;
using namespace qvn::application;

namespace {

/// @brief Answers each reading with the facts or the refusal it was given and remembers the ordinal it was asked.
class ScriptedReading final : public DeviceTopologyReading {
public:
    /// @brief Makes a reading that gives an answer.
    /// @param answer The facts or the refusal every reading gives.
    explicit ScriptedReading(std::expected<DeviceTopologyFacts, TunerError> answer) : answer_(std::move(answer)) {}

    /// @inheritdoc
    [[nodiscard]] std::expected<DeviceTopologyFacts, TunerError> read(std::size_t ordinal) const override
    {
        asked_ = ordinal;
        return answer_;
    }

    /// @brief Gets the ordinal of the last reading.
    /// @return The ordinal.
    [[nodiscard]] std::size_t asked() const noexcept { return asked_; }

private:
    /// @brief The facts or the refusal every reading gives.
    std::expected<DeviceTopologyFacts, TunerError> answer_;
    /// @brief The ordinal the last reading was asked for.
    mutable std::size_t asked_ = 0;
};

/// @brief Makes the inventory entry of a device.
/// @param systems The delivery systems the inventory names.
/// @return The device.
TunerDevice device_with(std::vector<std::string> systems)
{
    return TunerDevice{.name = "Hauppauge WinTV-dualHD", .detail = {}, .systems = std::move(systems), .vendor_id = 0x2040, .product_id = 0x826D};
}

/// @brief Finds a step of a passport.
/// @param passport The passport.
/// @param kind The step.
/// @return The step, which must be there.
const ProbeStep& step_of(const DevicePassport& passport, ProbeStepKind kind)
{
    const auto found = std::ranges::find(passport.steps, kind, &ProbeStep::step);
    REQUIRE(found != passport.steps.end());
    return *found;
}

} // namespace

TEST_CASE("The passport of a Windows device states what the topology read and nothing it did not", "[passport][topology]")
{
    DeviceTopologyFacts facts;
    facts.vendor_id = 0x2040;
    facts.product_id = 0x8268;
    facts.demodulator_nodes = 2;
    facts.tuner_group = 3;
    facts.signal_statistics = true;
    facts.vendor_extension = true;
    facts.driver_name = "Hauppauge";
    facts.driver_version = "1.2.3.4";
    const ScriptedReading reading{facts};
    qvn::testing::RecordingDiagnostics diagnostics;

    const auto passport = TopologyPassportProbe(reading, diagnostics).probe(device_with({"DVB-T", "DVB-T2"}), 4);

    REQUIRE(passport.has_value());
    CHECK(reading.asked() == 4U);
    CHECK(passport->platform == PassportPlatform::windows);
    CHECK(passport->device.ordinal == 4U);
    CHECK(qvn::testing::present(passport->device.vendor_id) == 0x2040U);
    CHECK(qvn::testing::present(passport->device.product_id) == 0x8268U);
    CHECK(passport->device.model == DeviceText("Hauppauge WinTV-dualHD"));
    CHECK(qvn::testing::present(passport->device.driver.name) == DeviceText("Hauppauge"));
    CHECK(qvn::testing::present(passport->device.driver.version) == DeviceText("1.2.3.4"));
    CHECK(qvn::testing::present(passport->tuner_group) == 3U);
    REQUIRE(passport->systems.size() == 2U);
    CHECK(passport->systems[0].system == DeliverySystem::dvb_t);
    CHECK(passport->systems[1].system == DeliverySystem::dvb_t2);
    CHECK_FALSE(passport->systems[1].features.multiple_plp.has_value());
    CHECK(passport->notices.empty());
    CHECK_FALSE(passport->trial.has_value());
    REQUIRE(passport->measures.size() == 2U);
    CHECK(passport->measures[0] == Measure{MeasureKind::strength, MeasureUnit::percent, MeasureScale::uncalibrated, MeasureSource::bda_standard});
    CHECK(passport->measures[1] == Measure{MeasureKind::quality, MeasureUnit::percent, MeasureScale::uncalibrated, MeasureSource::bda_standard});
    CHECK(step_of(*passport, ProbeStepKind::open).result == ProbeResult::skipped);
    CHECK(step_of(*passport, ProbeStepKind::topology).result == ProbeResult::ok);
    CHECK(step_of(*passport, ProbeStepKind::driver).result == ProbeResult::ok);
    CHECK(step_of(*passport, ProbeStepKind::delivery_systems).result == ProbeResult::ok);
    CHECK(step_of(*passport, ProbeStepKind::statistics).result == ProbeResult::ok);
    CHECK(step_of(*passport, ProbeStepKind::vendor_registry).result == ProbeResult::ok);
    CHECK(diagnostics.count(DiagnosticLevel::info, "passport.topology") == 1U);
}

TEST_CASE("A friendly name or a driver text with a serial number or a device path leaves the machine without them", "[passport][topology]")
{
    DeviceTopologyFacts facts;
    facts.driver_name = "Maker 98765432 C:\\Drivers\\Maker";
    facts.driver_version = "1.2.3 \\\\?\\USB#VID_2040&PID_8268#5&1234567";
    const ScriptedReading reading{facts};
    qvn::testing::RecordingDiagnostics diagnostics;
    auto device = device_with({});
    device.name = "WinTV-dualHD SN1234567890 #0 {4D36E96E-E325-11CE-BFC1-08002BE10318}";

    const auto passport = TopologyPassportProbe(reading, diagnostics).probe(device, 0);

    REQUIRE(passport.has_value());
    for (const auto text : {passport->device.model.view(), qvn::testing::present(passport->device.driver.name).view(),
             qvn::testing::present(passport->device.driver.version).view()}) {
        INFO(text);
        CHECK(text.find("1234567") == std::string_view::npos);
        CHECK(text.find("98765432") == std::string_view::npos);
        CHECK(text.find_first_of("\\/#{}:") == std::string_view::npos);
    }
    CHECK(passport->device.model.view().starts_with("WinTV-dualHD"));
}

TEST_CASE("A device whose topology says nothing keeps the identifiers of the inventory and records each step as unsupported", "[passport][topology]")
{
    const ScriptedReading reading{DeviceTopologyFacts{}};
    qvn::testing::RecordingDiagnostics diagnostics;

    const auto passport = TopologyPassportProbe(reading, diagnostics).probe(device_with({}), 0);

    REQUIRE(passport.has_value());
    CHECK(qvn::testing::present(passport->device.vendor_id) == 0x2040U);
    CHECK(qvn::testing::present(passport->device.product_id) == 0x826DU);
    CHECK_FALSE(passport->device.driver.name.has_value());
    CHECK_FALSE(passport->device.driver.version.has_value());
    CHECK_FALSE(passport->tuner_group.has_value());
    CHECK(passport->systems.empty());
    CHECK(passport->measures.empty());
    CHECK(step_of(*passport, ProbeStepKind::delivery_systems).result == ProbeResult::unsupported);
    CHECK(step_of(*passport, ProbeStepKind::statistics).result == ProbeResult::unsupported);
    CHECK(step_of(*passport, ProbeStepKind::vendor_registry).result == ProbeResult::unsupported);
    CHECK(step_of(*passport, ProbeStepKind::topology).result == ProbeResult::ok);
    CHECK(step_of(*passport, ProbeStepKind::driver).result == ProbeResult::unsupported);
    CHECK(diagnostics.count(DiagnosticLevel::debug, "passport.topology") == 1U);
}

TEST_CASE("A driver the platform names by one of its texts is a driver that was read", "[passport][topology]")
{
    qvn::testing::RecordingDiagnostics diagnostics;
    DeviceTopologyFacts only_version;
    only_version.driver_version = "1.2.3.4";
    DeviceTopologyFacts only_name;
    only_name.driver_name = "Hauppauge";
    const ScriptedReading first{only_version};
    const ScriptedReading second{only_name};

    const auto by_version = TopologyPassportProbe(first, diagnostics).probe(device_with({}), 0);
    const auto by_name = TopologyPassportProbe(second, diagnostics).probe(device_with({}), 1);

    REQUIRE(by_version.has_value());
    REQUIRE(by_name.has_value());
    CHECK(step_of(*by_version, ProbeStepKind::driver).result == ProbeResult::ok);
    CHECK(step_of(*by_name, ProbeStepKind::driver).result == ProbeResult::ok);
    CHECK_FALSE(by_version->device.driver.name.has_value());
    CHECK_FALSE(by_name->device.driver.version.has_value());
}

TEST_CASE("A tuner on its own carries no group and the group of a shared receiver is a fact, not a claim about its demodulator", "[passport][topology]")
{
    qvn::testing::RecordingDiagnostics diagnostics;
    const DeviceTopologyFacts alone;
    DeviceTopologyFacts shared;
    shared.tuner_group = 1;
    shared.demodulator_nodes = 1;
    const ScriptedReading first{alone};
    const ScriptedReading second{shared};

    const auto on_its_own = TopologyPassportProbe(first, diagnostics).probe(device_with({}), 0);
    const auto grouped = TopologyPassportProbe(second, diagnostics).probe(device_with({}), 1);

    REQUIRE(on_its_own.has_value());
    REQUIRE(grouped.has_value());
    CHECK_FALSE(on_its_own->tuner_group.has_value());
    CHECK(qvn::testing::present(grouped->tuner_group) == 1U);
    CHECK(grouped->systems == on_its_own->systems);
    CHECK(grouped->measures == on_its_own->measures);
}

TEST_CASE("A system name this library has no system for is noticed once and a repeated name is listed once", "[passport][topology]")
{
    const ScriptedReading reading{DeviceTopologyFacts{}};
    qvn::testing::RecordingDiagnostics diagnostics;

    const auto passport = TopologyPassportProbe(reading, diagnostics).probe(device_with({"DVB-T", "DVB-X", "DVB-T", "DVB-Y"}), 0);

    REQUIRE(passport.has_value());
    REQUIRE(passport->systems.size() == 1U);
    CHECK(passport->systems[0].system == DeliverySystem::dvb_t);
    REQUIRE(passport->notices.size() == 1U);
    CHECK(passport->notices[0] == PassportNotice::unknown_delivery_system);
}

TEST_CASE("A refused topology reading is the refusal of the probe and is written as a warning", "[passport][topology]")
{
    const auto refusal = GENERATE(TunerError::gone, TunerError::failed, TunerError::busy);
    const ScriptedReading reading{std::unexpected(refusal)};
    qvn::testing::RecordingDiagnostics diagnostics;

    const auto passport = TopologyPassportProbe(reading, diagnostics).probe(device_with({"DVB-T"}), 9);

    REQUIRE_FALSE(passport.has_value());
    CHECK(passport.error() == refusal);
    CHECK(reading.asked() == 9U);
    CHECK(diagnostics.count(DiagnosticLevel::warning, "passport.topology") == 1U);
    CHECK(diagnostics.count(DiagnosticLevel::info, "passport.topology") == 0U);
}