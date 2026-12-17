#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "../support/recording_diagnostics.hpp"
#include "adapters/linuxdvb/linux_frontend_probe.hpp"

using namespace qvn;
using namespace qvn::adapters::linuxdvb;
using application::DeliverySystem;
using application::MeasureKind;
using application::MeasureScale;
using application::MeasureUnit;
using application::Modulation;
using application::PassportNotice;
using application::ProbeResult;
using application::ProbeStepKind;
using application::TunerDevice;
using application::TunerError;

namespace {

/// @brief The diagnostics of the probes that need none.
qvn::testing::RecordingDiagnostics quiet;

/// @brief The capability bits of a second generation terrestrial frontend.
constexpr std::uint32_t t2_caps = 0x400 | 0x800 | 0x2000 | 0x8000 | 0x200 | 0x4000000;

/// @brief What a scripted frontend answers, and how many times it was asked.
struct Script {
    std::expected<FrontendInfo, FrontendFault> info = FrontendInfo{"Scripted DVB-T2 Frontend", 47'000'000, 862'000'000, 0, 0, t2_caps};
    std::expected<std::vector<std::uint32_t>, FrontendFault> systems = std::vector<std::uint32_t>{3, 16};
    std::expected<StatisticsOffer, FrontendFault> statistics =
        StatisticsOffer{StatisticScale::decibel, StatisticScale::relative, StatisticScale::counter};
    /// @brief The fault opening gives, or nothing to open.
    std::optional<FrontendFault> open_fault;
    /// @brief How many times a frontend was opened.
    int opened = 0;
    /// @brief How many times the description was read.
    int info_reads = 0;
    /// @brief How many times the systems were read.
    int system_reads = 0;
    /// @brief How many times the statistics were read.
    int statistics_reads = 0;
    /// @brief How many sessions were closed.
    int closed = 0;
};

/// @brief A session that answers from a script and counts its closing.
class ScriptedSession final : public FrontendSession {
public:
    /// @brief Takes the script.
    /// @param script The script.
    explicit ScriptedSession(Script& script) : script_(script) {}
    /// @brief Counts the closing.
    ~ScriptedSession() override { ++script_.closed; }
    /// @inheritdoc
    std::expected<FrontendInfo, FrontendFault> info() override { ++script_.info_reads; return script_.info; }
    /// @inheritdoc
    std::expected<std::vector<std::uint32_t>, FrontendFault> delivery_systems() override { ++script_.system_reads; return script_.systems; }
    /// @inheritdoc
    std::expected<StatisticsOffer, FrontendFault> statistics() override { ++script_.statistics_reads; return script_.statistics; }

private:
    /// @brief The script.
    Script& script_;
};

/// @brief An opener that gives sessions over a script and remembers what it was asked.
class ScriptedOpener final : public FrontendOpener {
public:
    /// @brief Takes the script.
    /// @param script The script.
    explicit ScriptedOpener(Script& script) : script_(script) {}
    /// @inheritdoc
    std::expected<std::unique_ptr<FrontendSession>, FrontendFault> open(std::size_t adapter, std::size_t frontend) const override
    {
        ++script_.opened;
        last_adapter = adapter;
        last_frontend = frontend;
        if (script_.open_fault) { return std::unexpected(*script_.open_fault); }
        return std::make_unique<ScriptedSession>(script_);
    }
    /// @brief The adapter of the last request.
    mutable std::size_t last_adapter = 99;
    /// @brief The frontend of the last request.
    mutable std::size_t last_frontend = 99;

private:
    /// @brief The script.
    Script& script_;
};

/// @brief Makes a device that stands for a frontend.
/// @param name The device name.
/// @return The device.
TunerDevice device(std::string name = "/dev/dvb/adapter2/frontend1")
{
    return TunerDevice{.name = std::move(name), .detail = "", .systems = {"DVB-T"}, .vendor_id = 0x2040, .product_id = 0x8268};
}

/// @brief Finds a system in a passport and fails the case when it is absent.
/// @param passport The passport.
/// @param system The system.
/// @return The entry of the system.
const application::ReceptionSystem& system_named(const application::DevicePassport& passport, DeliverySystem system)
{
    const auto found = std::ranges::find(passport.systems, system, &application::ReceptionSystem::system);
    REQUIRE(found != passport.systems.end());
    return *found;
}

} // namespace

TEST_CASE("A frontend that offers everything is read into a full passport", "[linuxdvb][probe]")
{
    Script script;
    const ScriptedOpener opener(script);

    const auto passport = LinuxFrontendProbe(opener, quiet).probe(device(), 4);

    REQUIRE(passport);
    CHECK(opener.last_adapter == 2);
    CHECK(opener.last_frontend == 1);
    CHECK(passport->platform == application::PassportPlatform::linux_dvb);
    CHECK(passport->device.ordinal == 4);
    CHECK(passport->device.vendor_id == 0x2040);
    CHECK(passport->device.product_id == 0x8268);
    CHECK(passport->device.model.view() == "Scripted DVB-T2 Frontend");
    CHECK_FALSE(passport->device.driver.name);
    CHECK_FALSE(passport->device.driver.version);
    CHECK_FALSE(passport->tuner_group);
    CHECK_FALSE(passport->trial);
    CHECK(passport->notices.empty());

    REQUIRE(passport->systems.size() == 2);
    CHECK(passport->systems[0].system == DeliverySystem::dvb_t);
    CHECK(passport->systems[1].system == DeliverySystem::dvb_t2);
    const auto& second = system_named(*passport, DeliverySystem::dvb_t2);
    CHECK(second.frequency_hertz == application::ValueRange{47'000'000, 862'000'000});
    CHECK_FALSE(second.symbol_rate);
    CHECK(second.bandwidths_hertz.empty());
    CHECK(second.modulations == std::vector<Modulation>{Modulation::qpsk, Modulation::qam_16, Modulation::qam_64, Modulation::qam_256});
    CHECK(second.features.multiple_plp == true);
    CHECK(second.features.fec_auto == true);
    CHECK_FALSE(second.features.diseqc);
    CHECK(system_named(*passport, DeliverySystem::dvb_t).features.multiple_plp == std::nullopt);

    REQUIRE(passport->measures.size() == 3);
    CHECK(passport->measures[0] == application::Measure{MeasureKind::strength, MeasureUnit::dbm, MeasureScale::calibrated,
                                       application::MeasureSource::linux_dtv_stat});
    CHECK(passport->measures[1] == application::Measure{MeasureKind::quality, MeasureUnit::raw, MeasureScale::uncalibrated,
                                       application::MeasureSource::linux_dtv_stat});
    CHECK(passport->measures[2] == application::Measure{MeasureKind::ber, MeasureUnit::count, MeasureScale::calibrated,
                                       application::MeasureSource::linux_dtv_stat});

    const std::vector<application::ProbeStep> steps{{ProbeStepKind::open, ProbeResult::ok, std::nullopt},
        {ProbeStepKind::info, ProbeResult::ok, std::nullopt}, {ProbeStepKind::delivery_systems, ProbeResult::ok, std::nullopt},
        {ProbeStepKind::statistics, ProbeResult::ok, std::nullopt}};
    CHECK(passport->steps == steps);
}

TEST_CASE("The probe reads each thing once and closes the frontend it opened", "[linuxdvb][probe]")
{
    Script script;
    const ScriptedOpener opener(script);

    REQUIRE(LinuxFrontendProbe(opener, quiet).probe(device(), 0));

    CHECK(script.opened == 1);
    CHECK(script.info_reads == 1);
    CHECK(script.system_reads == 1);
    CHECK(script.statistics_reads == 1);
    CHECK(script.closed == 1);
}

TEST_CASE("Satellite frequencies are counted in kilohertz and only cable and satellite systems have a symbol rate", "[linuxdvb][probe]")
{
    Script script;
    script.info = FrontendInfo{"Scripted Multi Frontend", 950'000, 2'150'000, 1'000'000, 45'000'000, 0x400};
    script.systems = std::vector<std::uint32_t>{5, 6, 1, 3};
    const ScriptedOpener opener(script);

    const auto passport = LinuxFrontendProbe(opener, quiet).probe(device(), 0);

    REQUIRE(passport);
    CHECK(system_named(*passport, DeliverySystem::dvb_s).frequency_hertz == application::ValueRange{950'000'000, 2'150'000'000});
    CHECK(system_named(*passport, DeliverySystem::dvb_s2).symbol_rate == application::ValueRange{1'000'000, 45'000'000});
    CHECK(system_named(*passport, DeliverySystem::dvb_c).symbol_rate == application::ValueRange{1'000'000, 45'000'000});
    CHECK(system_named(*passport, DeliverySystem::dvb_c).frequency_hertz == application::ValueRange{950'000, 2'150'000});
    CHECK_FALSE(system_named(*passport, DeliverySystem::dvb_t).symbol_rate);
    CHECK(system_named(*passport, DeliverySystem::dvb_s2).features.multiple_plp == false);
    CHECK(system_named(*passport, DeliverySystem::dvb_s2).features.fec_auto == false);
}

TEST_CASE("A relative statistic is a raw value on no calibrated scale, whatever it measures", "[linuxdvb][probe]")
{
    Script script;
    script.statistics = StatisticsOffer{StatisticScale::relative, StatisticScale::relative, StatisticScale::not_available};
    const ScriptedOpener opener(script);

    const auto passport = LinuxFrontendProbe(opener, quiet).probe(device(), 0);

    REQUIRE(passport);
    REQUIRE(passport->measures.size() == 2);
    CHECK(passport->measures[0] == application::Measure{MeasureKind::strength, MeasureUnit::raw, MeasureScale::uncalibrated,
                                       application::MeasureSource::linux_dtv_stat});
    CHECK(passport->measures[1] == application::Measure{MeasureKind::quality, MeasureUnit::raw, MeasureScale::uncalibrated,
                                       application::MeasureSource::linux_dtv_stat});
}

TEST_CASE("The constellations of a second generation frontend are listed for DVB-S2 alone", "[linuxdvb][probe]")
{
    Script script;
    script.info = FrontendInfo{"Scripted Satellite Frontend", 950'000, 2'150'000, 1'000'000, 45'000'000, 0x400 | 0x10000000};
    script.systems = std::vector<std::uint32_t>{5, 6, 16};
    const ScriptedOpener opener(script);

    const auto passport = LinuxFrontendProbe(opener, quiet).probe(device(), 0);

    REQUIRE(passport);
    CHECK(system_named(*passport, DeliverySystem::dvb_s2).modulations ==
          std::vector<Modulation>{Modulation::qpsk, Modulation::psk_8, Modulation::apsk_16, Modulation::apsk_32});
    CHECK(system_named(*passport, DeliverySystem::dvb_s).modulations == std::vector<Modulation>{Modulation::qpsk});
    CHECK(system_named(*passport, DeliverySystem::dvb_t2).modulations == std::vector<Modulation>{Modulation::qpsk});
}

TEST_CASE("A DVB-S2 frontend without the second generation bit lists the classic constellation alone", "[linuxdvb][probe]")
{
    Script script;
    script.info = FrontendInfo{"Scripted Satellite Frontend", 950'000, 2'150'000, 1'000'000, 45'000'000, 0x400};
    script.systems = std::vector<std::uint32_t>{6};
    const ScriptedOpener opener(script);

    const auto passport = LinuxFrontendProbe(opener, quiet).probe(device(), 0);

    REQUIRE(passport);
    CHECK(system_named(*passport, DeliverySystem::dvb_s2).modulations == std::vector<Modulation>{Modulation::qpsk});
}

TEST_CASE("Vestigial sideband modulations belong to ATSC alone", "[linuxdvb][probe]")
{
    Script script;
    script.info = FrontendInfo{"Scripted ATSC Frontend", 54'000'000, 858'000'000, 0, 0, 0x200000 | 0x400000 | 0x2000 | 0x400};
    script.systems = std::vector<std::uint32_t>{11, 1};
    const ScriptedOpener opener(script);

    const auto passport = LinuxFrontendProbe(opener, quiet).probe(device(), 0);

    REQUIRE(passport);
    CHECK(system_named(*passport, DeliverySystem::atsc).modulations == std::vector<Modulation>{Modulation::vsb_8, Modulation::vsb_16});
    CHECK(system_named(*passport, DeliverySystem::dvb_c).modulations == std::vector<Modulation>{Modulation::qpsk, Modulation::qam_64});
}

TEST_CASE("A frontend that reports no range leaves the range empty", "[linuxdvb][probe]")
{
    Script script;
    script.info = FrontendInfo{"Scripted Frontend", 0, 0, 0, 0, 0};
    const ScriptedOpener opener(script);

    const auto passport = LinuxFrontendProbe(opener, quiet).probe(device(), 0);

    REQUIRE(passport);
    for (const auto& system : passport->systems) {
        CHECK_FALSE(system.frequency_hertz);
        CHECK_FALSE(system.symbol_rate);
        CHECK(system.modulations.empty());
        CHECK(system.features.fec_auto == false);
    }
}

TEST_CASE("A delivery system with no name here is noted once and left out", "[linuxdvb][probe]")
{
    Script script;
    script.systems = std::vector<std::uint32_t>{0, 3, 20, 99, 3};
    const ScriptedOpener opener(script);

    const auto passport = LinuxFrontendProbe(opener, quiet).probe(device(), 0);

    REQUIRE(passport);
    CHECK(passport->systems.size() == 2);
    CHECK(passport->notices == std::vector<PassportNotice>{PassportNotice::unknown_delivery_system});
}

TEST_CASE("A frontend that reports no statistic is noted and its step is unsupported", "[linuxdvb][probe]")
{
    Script script;
    script.statistics = StatisticsOffer{StatisticScale::not_available, StatisticScale::not_available, StatisticScale::not_available};
    const ScriptedOpener opener(script);

    const auto passport = LinuxFrontendProbe(opener, quiet).probe(device(), 0);

    REQUIRE(passport);
    CHECK(passport->measures.empty());
    CHECK(passport->notices == std::vector<PassportNotice>{PassportNotice::statistics_not_reported});
    CHECK(passport->steps.back() == application::ProbeStep{ProbeStepKind::statistics, ProbeResult::unsupported, std::nullopt});
}

TEST_CASE("A scale a statistic cannot be read in gives no measure", "[linuxdvb][probe]")
{
    Script script;
    script.statistics = StatisticsOffer{StatisticScale::counter, StatisticScale::counter, StatisticScale::decibel};
    const ScriptedOpener opener(script);

    const auto passport = LinuxFrontendProbe(opener, quiet).probe(device(), 0);

    REQUIRE(passport);
    CHECK(passport->measures.empty());
    CHECK(passport->notices == std::vector<PassportNotice>{PassportNotice::statistics_not_reported});
}

TEST_CASE("A scale the kernel reports and this build does not know is noted beside the measures that can be read", "[linuxdvb][probe]")
{
    Script script;
    script.statistics = StatisticsOffer{StatisticScale::decibel, StatisticScale::unrecognised, StatisticScale::counter};
    const ScriptedOpener opener(script);
    qvn::testing::RecordingDiagnostics diagnostics;

    const auto passport = LinuxFrontendProbe(opener, diagnostics).probe(device(), 0);

    REQUIRE(passport);
    CHECK(passport->measures.size() == 2);
    CHECK(passport->notices == std::vector<PassportNotice>{PassportNotice::statistic_scale_unknown});
    CHECK(diagnostics.count(application::DiagnosticLevel::warning) == 1);
}

TEST_CASE("A step that fails is recorded with its failure and the others still run", "[linuxdvb][probe]")
{
    Script script;
    script.info = std::unexpected(FrontendFault::busy);
    const ScriptedOpener opener(script);

    const auto passport = LinuxFrontendProbe(opener, quiet).probe(device(), 0);

    REQUIRE(passport);
    CHECK(passport->device.model.view() == "unknown");
    REQUIRE(passport->systems.size() == 2);
    CHECK_FALSE(passport->systems[0].frequency_hertz);
    CHECK(passport->steps[1] == application::ProbeStep{ProbeStepKind::info, ProbeResult::failed, TunerError::busy});
    CHECK(passport->steps[2].result == ProbeResult::ok);
    CHECK(passport->steps[3].result == ProbeResult::ok);
}

TEST_CASE("Each fault of a step has its own result and code", "[linuxdvb][probe]")
{
    /// @brief A fault and what a step makes of it.
    struct Case {
        /// @brief The fault.
        FrontendFault fault;
        /// @brief The result of the step.
        ProbeResult result;
        /// @brief The failure of the step, if any.
        std::optional<TunerError> code;
    };
    const auto each = GENERATE(Case{FrontendFault::unsupported, ProbeResult::unsupported, std::nullopt},
        Case{FrontendFault::busy, ProbeResult::failed, TunerError::busy}, Case{FrontendFault::gone, ProbeResult::failed, TunerError::gone},
        Case{FrontendFault::failed, ProbeResult::failed, TunerError::failed});
    Script script;
    script.systems = std::unexpected(each.fault);
    script.statistics = std::unexpected(each.fault);
    const ScriptedOpener opener(script);

    const auto passport = LinuxFrontendProbe(opener, quiet).probe(device(), 0);

    REQUIRE(passport);
    CHECK(passport->systems.empty());
    CHECK(passport->measures.empty());
    CHECK(passport->steps[2] == application::ProbeStep{ProbeStepKind::delivery_systems, each.result, each.code});
    CHECK(passport->steps[3] == application::ProbeStep{ProbeStepKind::statistics, each.result, each.code});
}

TEST_CASE("A frontend that cannot be opened is a tuner failure and a name that is not a frontend is refused unopened", "[linuxdvb][probe]")
{
    Script script;
    const ScriptedOpener opener(script);
    const LinuxFrontendProbe probe(opener, quiet);

    for (const auto& [fault, expected] : {std::pair{FrontendFault::gone, TunerError::gone}, std::pair{FrontendFault::busy, TunerError::busy},
             std::pair{FrontendFault::failed, TunerError::failed}, std::pair{FrontendFault::unsupported, TunerError::failed}}) {
        script.open_fault = fault;
        const auto passport = probe.probe(device(), 0);
        REQUIRE_FALSE(passport);
        CHECK(passport.error() == expected);
    }
    CHECK(script.opened == 4);
    CHECK(script.closed == 0);

    script.opened = 0;
    for (const auto* name : {"", "HDHomeRun 1234", "/dev/dvb/adapter0/demux0", "/dev/video0"}) {
        const auto passport = probe.probe(device(name), 0);
        REQUIRE_FALSE(passport);
        CHECK(passport.error() == TunerError::failed);
    }
    CHECK(script.opened == 0);
}

TEST_CASE("A frontend name with a path in it reaches the passport without the path", "[linuxdvb][probe]")
{
    Script script;
    script.info = FrontendInfo{"Maker Model /dev/bus/usb/001/004 C:\\Users\\Someone", 47'000'000, 862'000'000, 0, 0, 0x400};
    const ScriptedOpener opener(script);

    const auto passport = LinuxFrontendProbe(opener, quiet).probe(device(), 0);

    REQUIRE(passport);
    CHECK(passport->device.model.view() == "Maker Model");
}
