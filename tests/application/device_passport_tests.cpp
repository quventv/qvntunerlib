#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <set>
#include <string>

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
