#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "application/device_selection.hpp"
#include "domain/multiplex.hpp"

using namespace qvn;
using application::CarrierAlternatives;
using application::DeliverySystem;
using application::DeviceQuirk;
using application::DeviceQuirkTable;
using application::DeviceSelection;
using application::PlanSystems;
using application::TunerDevice;
using Catch::Matchers::ContainsSubstring;

namespace {

/// @brief A plan of carrier groups given as they are.
class FixedPlan final : public application::CarrierPlan {
public:
    explicit FixedPlan(std::vector<CarrierAlternatives> groups) : groups_(std::move(groups)) {}
    [[nodiscard]] std::vector<CarrierAlternatives> groups() const override { return groups_; }

private:
    std::vector<CarrierAlternatives> groups_;
};

domain::Frequency frequency(std::uint64_t hertz)
{
    return domain::Frequency::from_hertz(hertz).value();
}

std::shared_ptr<const domain::Multiplex> terrestrial(domain::TerrestrialGeneration generation)
{
    return std::make_shared<domain::TerrestrialMultiplex>(frequency(474'000'000), 8'000'000u, std::nullopt, generation);
}

FixedPlan terrestrial_plan()
{
    return FixedPlan({CarrierAlternatives(terrestrial(domain::TerrestrialGeneration::first))});
}

TunerDevice device(std::string name, std::vector<std::string> systems)
{
    return TunerDevice{std::move(name), {}, std::move(systems)};
}

std::size_t chosen_of(const std::vector<TunerDevice>& devices, const std::vector<DeliverySystem>& needed, const DeviceQuirkTable* quirks = nullptr)
{
    const auto chosen = DeviceSelection().choose(devices, needed, quirks);
    REQUIRE(chosen.has_value());
    return *chosen;
}

} // namespace

TEST_CASE("A plan names each system its carriers need once, in the order they first need it", "[application][device]")
{
    const FixedPlan plan({
        CarrierAlternatives(terrestrial(domain::TerrestrialGeneration::first), {terrestrial(domain::TerrestrialGeneration::second)}),
        CarrierAlternatives(std::make_shared<domain::CableMultiplex>(frequency(330'000'000), 6'900'000u)),
        CarrierAlternatives(std::make_shared<domain::SatelliteMultiplex>(frequency(11'000'000'000), domain::Polarisation::horizontal, 27'500'000u,
            domain::SatelliteGeneration::second)),
        CarrierAlternatives(std::make_shared<domain::SatelliteMultiplex>(frequency(12'000'000'000), domain::Polarisation::vertical, 27'500'000u,
            domain::SatelliteGeneration::first)),
        CarrierAlternatives(std::make_shared<domain::AtscMultiplex>(frequency(177'000'000))),
        CarrierAlternatives(terrestrial(domain::TerrestrialGeneration::first))});

    CHECK(PlanSystems().of(plan) == std::vector<DeliverySystem>{DeliverySystem::dvb_t, DeliverySystem::dvb_t2, DeliverySystem::dvb_c,
        DeliverySystem::dvb_s2, DeliverySystem::dvb_s, DeliverySystem::atsc});
}

TEST_CASE("A terrestrial plan skips the cable filter of a receiver that has two and takes the terrestrial one", "[application][device]")
{
    const std::vector<TunerDevice> devices{device("Hauppauge WinTV-soloHD DVBC Tuner", {"DVB-C"}), device("Hauppauge WinTV-soloHD DVBT Tuner", {"DVB-T", "DVB-T2"})};

    CHECK(chosen_of(devices, PlanSystems().of(terrestrial_plan())) == 1);
}

TEST_CASE("The first device is kept when it receives the plan", "[application][device]")
{
    const std::vector<TunerDevice> devices{device("first", {"DVB-T"}), device("second", {"DVB-T"})};

    CHECK(chosen_of(devices, {DeliverySystem::dvb_t}) == 0);
}

TEST_CASE("A device that receives either alternative of a carrier is taken", "[application][device]")
{
    const std::vector<TunerDevice> devices{device("cable", {"DVB-C"}), device("second generation", {"DVB-T2"})};

    CHECK(chosen_of(devices, {DeliverySystem::dvb_t, DeliverySystem::dvb_t2}) == 1);
}

TEST_CASE("A device that lists no system cannot be judged and is taken as one that receives anything", "[application][device]")
{
    const std::vector<TunerDevice> devices{device("cable", {"DVB-C"}), device("unlisted", {})};

    CHECK(chosen_of(devices, {DeliverySystem::dvb_t}) == 1);
}

TEST_CASE("A system the quirk of a device removes is not counted for it", "[application][device]")
{
    DeviceQuirkTable quirks;
    REQUIRE(quirks.add(DeviceQuirk{0x2040, 0x8268, {DeliverySystem::dvb_t}}));
    TunerDevice quirked = device("quirked", {"DVB-T", "DVB-C"});
    quirked.vendor_id = 0x2040;
    quirked.product_id = 0x8268;
    const std::vector<TunerDevice> devices{quirked, device("plain", {"DVB-T"})};

    CHECK(chosen_of(devices, {DeliverySystem::dvb_t}, &quirks) == 1);
    CHECK(chosen_of(devices, {DeliverySystem::dvb_t}) == 0);
}

TEST_CASE("A name that is not a delivery system of the library is ignored", "[application][device]")
{
    const std::vector<TunerDevice> devices{device("odd", {"not-a-system"})};

    const auto chosen = DeviceSelection().choose(devices, std::vector<DeliverySystem>{DeliverySystem::dvb_t}, nullptr);

    CHECK_FALSE(chosen.has_value());
}

TEST_CASE("When no device receives the plan the refusal names every device with its systems and the systems asked", "[application][device]")
{
    const std::vector<TunerDevice> devices{device("Cable Tuner", {"DVB-C"}), device("Second Cable Tuner", {"DVB-C", "DVB-C2"})};

    const auto chosen = DeviceSelection().choose(devices, std::vector<DeliverySystem>{DeliverySystem::dvb_t, DeliverySystem::dvb_t2}, nullptr);

    REQUIRE_FALSE(chosen.has_value());
    CHECK(chosen.error().needed == std::vector<DeliverySystem>{DeliverySystem::dvb_t, DeliverySystem::dvb_t2});
    CHECK(chosen.error().found == devices);
    const auto text = DeviceSelection().describe(chosen.error());
    CHECK_THAT(text, ContainsSubstring("(DVB-T, DVB-T2)"));
    CHECK_THAT(text, ContainsSubstring("'Cable Tuner' (DVB-C)"));
    CHECK_THAT(text, ContainsSubstring("'Second Cable Tuner' (DVB-C, DVB-C2)"));
    CHECK_THAT(text, ContainsSubstring("--device"));
}

TEST_CASE("A refusal over no device says none were found", "[application][device]")
{
    const auto chosen = DeviceSelection().choose({}, std::vector<DeliverySystem>{DeliverySystem::dvb_t}, nullptr);

    REQUIRE_FALSE(chosen.has_value());
    CHECK_THAT(DeviceSelection().describe(chosen.error()), ContainsSubstring("tuners found are none"));
}

TEST_CASE("A device receives the plan when it lists one of its systems, or lists none", "[application][device]")
{
    const std::vector<DeliverySystem> needed{DeliverySystem::dvb_t, DeliverySystem::dvb_t2};

    CHECK(DeviceSelection().receives(device("terrestrial", {"DVB-T2"}), needed, nullptr));
    CHECK(DeviceSelection().receives(device("unlisted", {}), needed, nullptr));
    CHECK_FALSE(DeviceSelection().receives(device("cable", {"DVB-C"}), needed, nullptr));
    CHECK_FALSE(DeviceSelection().receives(device("odd", {"not-a-system"}), needed, nullptr));
}

TEST_CASE("The mismatch sentence names the device, what it receives and what the plan asks for", "[application][device]")
{
    const auto text = DeviceSelection().describe_mismatch(device("Cable Tuner", {"DVB-C", "DVB-C2"}),
        std::vector<DeliverySystem>{DeliverySystem::dvb_t, DeliverySystem::dvb_t2}, nullptr);

    CHECK_THAT(text, ContainsSubstring("The tuner 'Cable Tuner' receives DVB-C, DVB-C2"));
    CHECK_THAT(text, ContainsSubstring("the plan asks for DVB-T, DVB-T2"));
    CHECK_THAT(text, ContainsSubstring("no carrier can be tried"));
    CHECK_THAT(text, ContainsSubstring("--device"));
}
