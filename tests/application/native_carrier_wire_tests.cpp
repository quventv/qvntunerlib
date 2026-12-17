#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "adapters/native_carrier_wire.hpp"

using namespace qvn;

namespace {

/// @brief A terrestrial carrier as the wire holds it.
constexpr qvn_native_carrier terrestrial{546'000'000, 8'000'000, 0, QVN_NATIVE_TERRESTRIAL, -1, 0, 0};
/// @brief A cable carrier as the wire holds it.
constexpr qvn_native_carrier cable{114'000'000, 0, 6'900'000, QVN_NATIVE_CABLE, -1, 0, 0};
/// @brief A satellite carrier as the wire holds it.
constexpr qvn_native_carrier satellite{11'700'000'000, 0, 27'500'000, QVN_NATIVE_SATELLITE, -1, QVN_NATIVE_VERTICAL, 1};
/// @brief An ATSC carrier as the wire holds it.
constexpr qvn_native_carrier atsc{546'000'000, 0, 0, QVN_NATIVE_ATSC, -1, 0, 0};

/// @brief Makes a frequency.
/// @param value The frequency in hertz.
/// @return The frequency.
domain::Frequency hertz(std::uint64_t value)
{
    return domain::Frequency::from_hertz(value).value();
}

} // namespace

TEST_CASE("Every polarisation goes to the wire and comes back as itself", "[adapters][wire]")
{
    const auto polarisation = GENERATE(domain::Polarisation::horizontal, domain::Polarisation::vertical, domain::Polarisation::left,
        domain::Polarisation::right);
    const domain::SatelliteMultiplex multiplex(hertz(11'700'000'000), polarisation, 27'500'000, domain::SatelliteGeneration::second);
    adapters::CarrierWireWriter writer;

    const auto wire = multiplex.accept(writer);
    const auto back = adapters::carrier_from_wire(wire);

    REQUIRE(back);
    const auto* const restored = dynamic_cast<const domain::SatelliteMultiplex*>(back->get());
    REQUIRE(restored != nullptr);
    CHECK(restored->polarisation() == polarisation);
    CHECK(restored->symbol_rate() == 27'500'000);
    CHECK(restored->generation() == domain::SatelliteGeneration::second);
}

TEST_CASE("The writer gives each kind of multiplex its fields", "[adapters][wire]")
{
    adapters::CarrierWireWriter writer;
    const domain::TerrestrialMultiplex piped(hertz(546'000'000), 8'000'000, domain::Plp::from(5).value());
    const domain::TerrestrialMultiplex plain(hertz(546'000'000), 7'000'000, std::nullopt);
    const domain::CableMultiplex wired(hertz(114'000'000), 6'900'000);
    const domain::AtscMultiplex over_the_air(hertz(177'000'000));

    const auto with_pipe = piped.accept(writer);
    const auto without = plain.accept(writer);
    const auto on_cable = wired.accept(writer);
    const auto american = over_the_air.accept(writer);

    CHECK(with_pipe.plp == 5);
    CHECK(with_pipe.second_generation == 1);
    CHECK(without.plp == -1);
    CHECK(without.second_generation == 0);
    CHECK(without.bandwidth == 7'000'000);
    CHECK(on_cable.symbol_rate == 6'900'000);
    CHECK(on_cable.delivery == QVN_NATIVE_CABLE);
    CHECK(american.delivery == QVN_NATIVE_ATSC);
    CHECK(american.hz == 177'000'000);
}

TEST_CASE("A carrier of each system is read from its fields", "[adapters][wire]")
{
    const auto from_terrestrial = adapters::carrier_from_wire(terrestrial);
    const auto from_cable = adapters::carrier_from_wire(cable);
    const auto from_satellite = adapters::carrier_from_wire(satellite);
    const auto from_atsc = adapters::carrier_from_wire(atsc);

    REQUIRE(from_terrestrial);
    REQUIRE(from_cable);
    REQUIRE(from_satellite);
    REQUIRE(from_atsc);
    CHECK(dynamic_cast<const domain::TerrestrialMultiplex*>(from_terrestrial->get()) != nullptr);
    CHECK(dynamic_cast<const domain::CableMultiplex*>(from_cable->get()) != nullptr);
    CHECK(dynamic_cast<const domain::SatelliteMultiplex*>(from_satellite->get()) != nullptr);
    CHECK(dynamic_cast<const domain::AtscMultiplex*>(from_atsc->get()) != nullptr);
}

TEST_CASE("A terrestrial carrier with a pipe is second generation and one without a pipe may be either", "[adapters][wire]")
{
    auto piped = terrestrial;
    piped.plp = 7;
    piped.second_generation = 1;
    auto second = terrestrial;
    second.second_generation = 1;

    const auto piped_carrier = adapters::carrier_from_wire(piped);
    const auto first_carrier = adapters::carrier_from_wire(terrestrial);
    const auto second_carrier = adapters::carrier_from_wire(second);
    REQUIRE(piped_carrier);
    REQUIRE(first_carrier);
    REQUIRE(second_carrier);
    const auto* const with_pipe = dynamic_cast<const domain::TerrestrialMultiplex*>(piped_carrier->get());
    const auto* const first = dynamic_cast<const domain::TerrestrialMultiplex*>(first_carrier->get());
    const auto* const without_pipe = dynamic_cast<const domain::TerrestrialMultiplex*>(second_carrier->get());

    REQUIRE(with_pipe != nullptr);
    REQUIRE(first != nullptr);
    REQUIRE(without_pipe != nullptr);
    CHECK(with_pipe->plp().value().value() == 7);
    CHECK(first->generation() == domain::TerrestrialGeneration::first);
    CHECK(without_pipe->generation() == domain::TerrestrialGeneration::second);
}

TEST_CASE("A field that cannot describe its system is refused", "[adapters][wire]")
{
    const auto make = [](qvn_native_carrier base, auto change) {
        change(base);
        return base;
    };
    using Refusal = adapters::CarrierRefusal;
    const std::vector<std::pair<qvn_native_carrier, Refusal>> refused{
        {make(terrestrial, [](auto& each) { each.delivery = 99; }), Refusal::delivery},
        {make(terrestrial, [](auto& each) { each.delivery = 0; }), Refusal::delivery},
        {make(terrestrial, [](auto& each) { each.hz = 1; }), Refusal::frequency},
        {make(terrestrial, [](auto& each) { each.hz = 20'000'000'000; }), Refusal::frequency},
        {make(terrestrial, [](auto& each) { each.plp = 256; }), Refusal::pipe},
        {make(terrestrial, [](auto& each) { each.plp = -2; }), Refusal::pipe},
        {make(terrestrial, [](auto& each) { each.plp = 3; each.second_generation = 0; }), Refusal::terrestrial},
        {make(terrestrial, [](auto& each) { each.bandwidth = 0; }), Refusal::terrestrial},
        {make(terrestrial, [](auto& each) { each.second_generation = 2; }), Refusal::terrestrial},
        {make(terrestrial, [](auto& each) { each.polarisation = 1; }), Refusal::terrestrial},
        {make(terrestrial, [](auto& each) { each.symbol_rate = 1; }), Refusal::terrestrial},
        {make(cable, [](auto& each) { each.symbol_rate = 0; }), Refusal::symbol_rate},
        {make(cable, [](auto& each) { each.bandwidth = 8'000'000; }), Refusal::cable},
        {make(cable, [](auto& each) { each.polarisation = 1; }), Refusal::cable},
        {make(cable, [](auto& each) { each.second_generation = 1; }), Refusal::cable},
        {make(satellite, [](auto& each) { each.polarisation = 4; }), Refusal::polarisation},
        {make(satellite, [](auto& each) { each.polarisation = -1; }), Refusal::polarisation},
        {make(satellite, [](auto& each) { each.symbol_rate = 0; }), Refusal::satellite},
        {make(satellite, [](auto& each) { each.second_generation = 2; }), Refusal::satellite},
        {make(satellite, [](auto& each) { each.plp = 0; }), Refusal::satellite},
        {make(atsc, [](auto& each) { each.bandwidth = 6'000'000; }), Refusal::atsc},
        {make(atsc, [](auto& each) { each.symbol_rate = 1; }), Refusal::atsc},
        {make(atsc, [](auto& each) { each.plp = 0; }), Refusal::atsc},
        {make(atsc, [](auto& each) { each.polarisation = 1; }), Refusal::atsc},
        {make(atsc, [](auto& each) { each.second_generation = 1; }), Refusal::atsc}};

    for (std::size_t at = 0; at < refused.size(); ++at) {
        INFO("case " << at);
        const auto read = adapters::carrier_from_wire(refused[at].first);
        REQUIRE_FALSE(read);
        CHECK(read.error() == refused[at].second);
    }
}