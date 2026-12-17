#include <cstddef>
#include <set>
#include <string>
#include <string_view>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "application/device_passport.hpp"

using namespace qvn::application;

TEST_CASE("A device text keeps the model and cuts what follows a path or an instance mark", "[passport][model]")
{
    struct Case {
        std::string text;
        std::string expected;
    };
    const auto each = GENERATE(
        Case{"WinTV-soloHD", "WinTV-soloHD"}, Case{"Hauppauge WinTV (soloHD) v2.1+", "Hauppauge WinTV (soloHD) v2.1+"},
        Case{"  two   spaces  ", "two spaces"}, Case{"PCTV 292e\\Instance_0001", "PCTV 292e"},
        Case{"Tuner #vid_2040&pid_8268#5&2d5a", "Tuner"}, Case{"Tuner {GUID-1234}", "Tuner"},
        Case{"C:\\Users\\Someone\\Device", "C"}, Case{"/dev/dvb/adapter0/frontend0", ""}, Case{"Tuner/adapter0", "Tuner"},
        Case{"Tuner\tTab\nNew", "TunerTabNew"}, Case{"Tuner \xC3\xA9 caf\xC3\xA9", "Tuner caf"},
        Case{"", ""}, Case{"   ", ""}, Case{"#", ""}, Case{std::string("a\0b", 3), "ab"});
    INFO(each.text);
    const auto name = DeviceText(each.text);
    CHECK(name.view() == (each.expected.empty() ? "unknown" : each.expected));
}

TEST_CASE("A device text stops at its length limit and never ends in a space", "[passport][model]")
{
    CHECK(DeviceText(std::string(DeviceText::max_length, 'a')).view().size() == DeviceText::max_length);
    CHECK(DeviceText(std::string(DeviceText::max_length + 1, 'a')).view().size() == DeviceText::max_length);
    CHECK(DeviceText(std::string(DeviceText::max_length - 1, 'a') + " b").view() == std::string(DeviceText::max_length - 1, 'a'));
    CHECK(DeviceText(std::string(1000, 'x')).view().size() == DeviceText::max_length);
    CHECK(DeviceText("a") == DeviceText("a"));
    CHECK_FALSE(DeviceText("a") == DeviceText("b"));
}

TEST_CASE("Every enumerator of a passport vocabulary has its own code", "[passport]")
{
    std::set<std::string_view> platforms;
    for (const auto each : {PassportPlatform::windows, PassportPlatform::linux_dvb, PassportPlatform::macos, PassportPlatform::network}) {
        CHECK(code_of(each) != "unknown");
        platforms.insert(code_of(each));
    }
    CHECK(platforms.size() == 4);

    std::set<std::string_view> results;
    for (const auto each : {ProbeResult::ok, ProbeResult::unsupported, ProbeResult::failed, ProbeResult::skipped}) {
        CHECK(code_of(each) != "unknown");
        results.insert(code_of(each));
    }
    CHECK(results.size() == 4);

    std::set<std::string_view> kinds;
    for (const auto each : {MeasureKind::strength, MeasureKind::quality, MeasureKind::snr, MeasureKind::ber}) {
        CHECK(code_of(each) != "unknown");
        kinds.insert(code_of(each));
    }
    CHECK(kinds.size() == 4);

    std::set<std::string_view> units;
    for (const auto each : {MeasureUnit::dbm, MeasureUnit::db, MeasureUnit::percent, MeasureUnit::raw, MeasureUnit::count}) {
        CHECK(code_of(each) != "unknown");
        units.insert(code_of(each));
    }
    CHECK(units.size() == 5);

    std::set<std::string_view> scales;
    for (const auto each : {MeasureScale::calibrated, MeasureScale::uncalibrated, MeasureScale::unknown}) { scales.insert(code_of(each)); }
    CHECK(scales.size() == 3);

    std::set<std::string_view> sources;
    for (const auto each : {MeasureSource::bda_vendor, MeasureSource::bda_standard, MeasureSource::linux_dtv_stat, MeasureSource::usb_socket,
             MeasureSource::sat_ip}) {
        CHECK(code_of(each) != "unknown");
        sources.insert(code_of(each));
    }
    CHECK(sources.size() == 5);
}

TEST_CASE("Every delivery system, modulation, probe step and notice has its own code", "[passport]")
{
    std::set<std::string_view> systems;
    for (const auto each : {DeliverySystem::dvb_s, DeliverySystem::dvb_s2, DeliverySystem::dvb_s_turbo, DeliverySystem::dvb_t,
             DeliverySystem::dvb_t2, DeliverySystem::dvb_c, DeliverySystem::dvb_c_annex_b, DeliverySystem::dvb_c_annex_c, DeliverySystem::dvb_c2,
             DeliverySystem::dvb_h, DeliverySystem::isdb_s, DeliverySystem::isdb_t, DeliverySystem::isdb_c, DeliverySystem::atsc,
             DeliverySystem::atsc_mh, DeliverySystem::dtmb, DeliverySystem::cmmb, DeliverySystem::dab, DeliverySystem::dss}) {
        CHECK(code_of(each) != "unknown");
        systems.insert(code_of(each));
    }
    CHECK(systems.size() == 19);

    std::set<std::string_view> modulations;
    for (const auto each : {Modulation::qpsk, Modulation::qam_16, Modulation::qam_32, Modulation::qam_64, Modulation::qam_128,
             Modulation::qam_256, Modulation::vsb_8, Modulation::vsb_16, Modulation::psk_8, Modulation::apsk_16, Modulation::apsk_32}) {
        CHECK(code_of(each) != "unknown");
        modulations.insert(code_of(each));
    }
    CHECK(modulations.size() == 11);

    std::set<std::string_view> steps;
    for (const auto each : {ProbeStepKind::open, ProbeStepKind::info, ProbeStepKind::delivery_systems, ProbeStepKind::statistics,
             ProbeStepKind::topology, ProbeStepKind::driver, ProbeStepKind::vendor_registry, ProbeStepKind::trial}) {
        CHECK(code_of(each) != "unknown");
        steps.insert(code_of(each));
    }
    CHECK(steps.size() == 8);

    std::set<std::string_view> notices;
    for (const auto each : {PassportNotice::bda_unknown, PassportNotice::bda_uncalibrated, PassportNotice::bda_malformed_id,
             PassportNotice::unknown_delivery_system, PassportNotice::statistics_not_reported, PassportNotice::quirk_applied,
             PassportNotice::statistic_scale_unknown}) {
        CHECK(code_of(each) != "unknown");
        notices.insert(code_of(each));
    }
    CHECK(notices.size() == 7);
}

TEST_CASE("A delivery system keeps the name the tuner inventory gives it", "[passport]")
{
    CHECK(code_of(DeliverySystem::dvb_t) == "DVB-T");
    CHECK(code_of(DeliverySystem::dvb_t2) == "DVB-T2");
    CHECK(code_of(DeliverySystem::dvb_c) == "DVB-C");
    CHECK(code_of(DeliverySystem::isdb_t) == "ISDB-T");
}

TEST_CASE("A run of six or more digits is taken out of a text and a shorter one stays", "[passport][text]")
{
    struct Case {
        const char* given;
        const char* kept;
    };
    const auto each = GENERATE(Case{"Tuner SN 1234567", "Tuner SN"}, Case{"Tuner 12345", "Tuner 12345"}, Case{"Tuner 123456", "Tuner"},
        Case{"A1234567B", "AB"}, Case{"PCTV 290e 2040 8268", "PCTV 290e 2040 8268"}, Case{"12345 6", "12345 6"},
        Case{"Model 123456 Rev 2", "Model Rev 2"}, Case{"1234567", "unknown"}, Case{"X 12345678901234567890 Y", "X Y"},
        Case{"ab123456cd789012ef", "abcdef"});
    INFO(each.given);

    CHECK(DeviceText(each.given).view() == each.kept);
}

TEST_CASE("A run of digits that the length limit would cut in two is still taken out whole", "[passport][text]")
{
    const std::string head(DeviceText::max_length - 3, 'a');

    const DeviceText text(head + "1234567");

    CHECK(text.view() == head);
}

TEST_CASE("Only the start of a very long driver text is read", "[passport][text]")
{
    const DeviceText text(std::string(DeviceText::max_scanned, 'a') + "ZZZ");

    CHECK(text.view().size() == DeviceText::max_length);
    CHECK(text.view().find('Z') == std::string_view::npos);
}

TEST_CASE("Every delivery system has its own row of traits, in the order of the enumeration", "[passport][traits]")
{
    REQUIRE(delivery_traits.size() == all_delivery_systems.size());
    for (std::size_t at = 0; at < delivery_traits.size(); ++at) {
        INFO(at);
        CHECK(static_cast<std::size_t>(delivery_traits[at].system) == at);
        CHECK(all_delivery_systems[at] == delivery_traits[at].system);
        CHECK(&traits_of(delivery_traits[at].system) == &delivery_traits[at]);
    }
}

TEST_CASE("The traits of each system are the ones its kind of reception has", "[passport][traits]")
{
    struct Case {
        DeliverySystem system;
        FrequencyUnit unit;
        bool symbol_rate;
        bool pipes;
        bool vestigial;
    };
    const auto each = GENERATE(Case{DeliverySystem::dvb_s, FrequencyUnit::kilohertz, true, false, false},
        Case{DeliverySystem::dvb_s2, FrequencyUnit::kilohertz, true, true, false}, Case{DeliverySystem::dvb_s_turbo, FrequencyUnit::kilohertz, true, false, false},
        Case{DeliverySystem::isdb_s, FrequencyUnit::kilohertz, true, false, false}, Case{DeliverySystem::dss, FrequencyUnit::kilohertz, true, false, false},
        Case{DeliverySystem::dvb_t, FrequencyUnit::hertz, false, false, false}, Case{DeliverySystem::dvb_t2, FrequencyUnit::hertz, false, true, false},
        Case{DeliverySystem::dvb_c, FrequencyUnit::hertz, true, false, false}, Case{DeliverySystem::dvb_c_annex_b, FrequencyUnit::hertz, true, false, false},
        Case{DeliverySystem::dvb_c_annex_c, FrequencyUnit::hertz, true, false, false}, Case{DeliverySystem::dvb_c2, FrequencyUnit::hertz, true, true, false},
        Case{DeliverySystem::isdb_c, FrequencyUnit::hertz, true, false, false}, Case{DeliverySystem::atsc, FrequencyUnit::hertz, false, false, true},
        Case{DeliverySystem::atsc_mh, FrequencyUnit::hertz, false, false, true}, Case{DeliverySystem::dvb_h, FrequencyUnit::hertz, false, false, false},
        Case{DeliverySystem::isdb_t, FrequencyUnit::hertz, false, false, false}, Case{DeliverySystem::dtmb, FrequencyUnit::hertz, false, false, false},
        Case{DeliverySystem::cmmb, FrequencyUnit::hertz, false, false, false}, Case{DeliverySystem::dab, FrequencyUnit::hertz, false, false, false});
    INFO(code_of(each.system));

    const auto& traits = traits_of(each.system);

    CHECK(traits.frequency_unit == each.unit);
    CHECK(traits.symbol_rate == each.symbol_rate);
    CHECK(traits.pipes == each.pipes);
    CHECK(traits.vestigial == each.vestigial);
}