#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "../delivery/device_passport_fixtures.hpp"
#include "application/device_quirks.hpp"

using namespace qvn;
using namespace qvn::application;

namespace {

/// @brief Answers each probe with a passport it was given and counts the calls.
class FixedProbe final : public DeviceCapabilityProbe {
public:
    explicit FixedProbe(std::expected<DevicePassport, TunerError> answer) : answer_(std::move(answer)) {}

    std::expected<DevicePassport, TunerError> probe(const TunerDevice&, std::size_t) const override
    {
        ++calls;
        return answer_;
    }

    mutable int calls = 0;

private:
    std::expected<DevicePassport, TunerError> answer_;
};

TunerDevice device(std::optional<std::uint16_t> vendor, std::optional<std::uint16_t> product)
{
    return TunerDevice{"Tuner", "", {}, vendor, product};
}

DevicePassport with_systems()
{
    auto passport = testing::bare_passport();
    for (const auto system : {DeliverySystem::dvb_t, DeliverySystem::dvb_c, DeliverySystem::dvb_t2}) {
        passport.systems.push_back({system, std::nullopt, std::nullopt, {}, {}, {}});
    }
    return passport;
}

std::vector<DeliverySystem> names_of(const DevicePassport& passport)
{
    std::vector<DeliverySystem> names;
    for (const auto& each : passport.systems) { names.push_back(each.system); }
    return names;
}

} // namespace

TEST_CASE("A table is read from lines naming a device and the systems it cannot tune", "[quirks]")
{
    const auto table = DeviceQuirkReader().read("2040:8268 without DVB-C DVB-T2\n# a comment\n\n  0fe9:db78\twithout DVB-S2 # after\r\n");

    REQUIRE(table.has_value());
    CHECK(table->size() == 2);
    CHECK(table->find(0x2040, 0x8268)->unusable == std::vector<DeliverySystem>{DeliverySystem::dvb_c, DeliverySystem::dvb_t2});
    CHECK(table->find(0x0FE9, 0xDB78)->unusable == std::vector<DeliverySystem>{DeliverySystem::dvb_s2});
    CHECK_FALSE(table->find(0x2040, 0x8269).has_value());
}

TEST_CASE("Empty text and text of comments give an empty table", "[quirks]")
{
    const auto text = GENERATE(as<std::string>{}, "", "\n\n", "# nothing\n   \n\t# still nothing");

    const auto table = DeviceQuirkReader().read(text);

    REQUIRE(table.has_value());
    CHECK(table->size() == 0);
}

TEST_CASE("A system named twice on a line is kept once", "[quirks]")
{
    const auto table = DeviceQuirkReader().read("2040:8268 without DVB-C DVB-C");

    REQUIRE(table.has_value());
    CHECK(table->find(0x2040, 0x8268)->unusable == std::vector<DeliverySystem>{DeliverySystem::dvb_c});
}

TEST_CASE("Every delivery system a passport names can be named in a table", "[quirks]")
{
    const auto system = GENERATE(DeliverySystem::dvb_s, DeliverySystem::dvb_s2, DeliverySystem::dvb_s_turbo, DeliverySystem::dvb_t, DeliverySystem::dvb_t2,
        DeliverySystem::dvb_c, DeliverySystem::dvb_c_annex_b, DeliverySystem::dvb_c_annex_c, DeliverySystem::dvb_c2, DeliverySystem::dvb_h,
        DeliverySystem::isdb_s, DeliverySystem::isdb_t, DeliverySystem::isdb_c, DeliverySystem::atsc, DeliverySystem::atsc_mh, DeliverySystem::dtmb,
        DeliverySystem::cmmb, DeliverySystem::dab, DeliverySystem::dss);
    INFO(code_of(system));

    const auto table = DeviceQuirkReader().read("1234:abcd without " + std::string(code_of(system)));

    REQUIRE(table.has_value());
    CHECK(table->find(0x1234, 0xABCD)->unusable == std::vector<DeliverySystem>{system});
}

TEST_CASE("A line that is not valid is refused with its number and fault", "[quirks]")
{
    struct Case {
        const char* text;
        std::size_t line;
        QuirkFault fault;
    };
    const auto each = GENERATE(Case{"zzzz:0001 without DVB-C", 1, QuirkFault::identifier}, Case{"2040-8268 without DVB-C", 1, QuirkFault::identifier},
        Case{"204:08268 without DVB-C", 1, QuirkFault::identifier}, Case{"20400:8268 without DVB-C", 1, QuirkFault::identifier},
        Case{"2040:826 without DVB-C", 1, QuirkFault::identifier}, Case{"+040:8268 without DVB-C", 1, QuirkFault::identifier},
        Case{"\n\n2040:8268", 3, QuirkFault::directive}, Case{"2040:8268 with DVB-C", 1, QuirkFault::directive},
        Case{"2040:8268 without", 1, QuirkFault::no_systems}, Case{"# x\n2040:8268 without DVB-X", 2, QuirkFault::system},
        Case{"2040:8268 without dvb-c", 1, QuirkFault::system}, Case{"2040:8268 without DVB-C\n2040:8268 without DVB-T", 2, QuirkFault::duplicate},
        Case{"2040:8268 without DVB-C\n2040:8269 without DVB-C\n2040:8268 without DVB-S", 3, QuirkFault::duplicate});
    INFO(each.text);

    const auto table = DeviceQuirkReader().read(each.text);

    REQUIRE_FALSE(table.has_value());
    CHECK(table.error() == QuirkError{each.line, each.fault});
}

TEST_CASE("Each fault has its own code", "[quirks]")
{
    CHECK(code_of(QuirkFault::identifier) == "quirk.identifier");
    CHECK(code_of(QuirkFault::directive) == "quirk.directive");
    CHECK(code_of(QuirkFault::system) == "quirk.system");
    CHECK(code_of(QuirkFault::no_systems) == "quirk.no_systems");
    CHECK(code_of(QuirkFault::duplicate) == "quirk.duplicate");
}

TEST_CASE("A table refuses two quirks for one device", "[quirks]")
{
    CHECK_THROWS_AS(DeviceQuirkTable({{0x2040, 0x8268, {DeliverySystem::dvb_c}}, {0x2040, 0x8268, {DeliverySystem::dvb_t}}}), std::invalid_argument);
    CHECK_NOTHROW(DeviceQuirkTable({{0x2040, 0x8268, {}}, {0x2040, 0x8269, {}}}));
}

TEST_CASE("A device with no identifier has no quirk", "[quirks]")
{
    const DeviceQuirkTable table({{0x2040, 0x8268, {DeliverySystem::dvb_c}}});

    CHECK_FALSE(table.find(std::nullopt, 0x8268).has_value());
    CHECK_FALSE(table.find(0x2040, std::nullopt).has_value());
    CHECK_FALSE(table.find(std::nullopt, std::nullopt).has_value());
    CHECK(table.find(0x2040, 0x8268).has_value());
}

TEST_CASE("The quirk of a device takes its systems out of the passport and says so", "[quirks]")
{
    const FixedProbe inner(with_systems());
    const QuirkedDeviceProbe probe(inner, DeviceQuirkTable({{0x2040, 0x8268, {DeliverySystem::dvb_c, DeliverySystem::dvb_s}}}));

    const auto passport = probe.probe(device(0x2040, 0x8268), 2);

    REQUIRE(passport.has_value());
    CHECK(names_of(*passport) == std::vector<DeliverySystem>{DeliverySystem::dvb_t, DeliverySystem::dvb_t2});
    CHECK(passport->notices == std::vector<PassportNotice>{PassportNotice::quirk_applied});
}

TEST_CASE("A quirk that removes nothing leaves the passport as read", "[quirks]")
{
    const FixedProbe inner(with_systems());
    const QuirkedDeviceProbe probe(inner, DeviceQuirkTable({{0x2040, 0x8268, {DeliverySystem::dvb_s}}}));

    const auto passport = probe.probe(device(0x2040, 0x8268), 2);

    REQUIRE(passport.has_value());
    CHECK(*passport == with_systems());
}

TEST_CASE("The notice is not written twice", "[quirks]")
{
    auto read = with_systems();
    read.notices = {PassportNotice::quirk_applied};
    const FixedProbe inner(read);
    const QuirkedDeviceProbe probe(inner, DeviceQuirkTable({{0x2040, 0x8268, {DeliverySystem::dvb_c}}}));

    const auto passport = probe.probe(device(0x2040, 0x8268), 2);

    REQUIRE(passport.has_value());
    CHECK(passport->notices == std::vector<PassportNotice>{PassportNotice::quirk_applied});
}

TEST_CASE("Another device, or one with no identifier, is read as the inner probe read it", "[quirks]")
{
    const FixedProbe inner(with_systems());
    const QuirkedDeviceProbe probe(inner, DeviceQuirkTable({{0x2040, 0x8268, {DeliverySystem::dvb_c}}}));

    const auto other = probe.probe(device(0x2040, 0x8269), 0);
    const auto anonymous = probe.probe(device(std::nullopt, std::nullopt), 1);

    REQUIRE(other.has_value());
    REQUIRE(anonymous.has_value());
    CHECK(*other == with_systems());
    CHECK(*anonymous == with_systems());
    CHECK(inner.calls == 2);
}

TEST_CASE("A refusal of the inner probe is passed on and the table is not consulted", "[quirks]")
{
    const FixedProbe inner(std::unexpected(TunerError::failed));
    const QuirkedDeviceProbe probe(inner, DeviceQuirkTable({{0x2040, 0x8268, {DeliverySystem::dvb_c}}}));

    const auto passport = probe.probe(device(0x2040, 0x8268), 2);

    REQUIRE_FALSE(passport.has_value());
    CHECK(passport.error() == TunerError::failed);
}