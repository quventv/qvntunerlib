#include <cstdint>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "domain/multiplex.hpp"

using namespace qvn::domain;

namespace {

/// @brief Describes a multiplex by its kind and what that kind owns.
class Describe final : public MultiplexVisitor<std::string> {
public:
    /// @inheritdoc
    std::string visit(const TerrestrialMultiplex& multiplex) override
    {
        return "terrestrial " + std::to_string(multiplex.bandwidth_hertz()) + (multiplex.plp() ? " plp " + std::to_string(multiplex.plp()->value()) : "");
    }

    /// @inheritdoc
    std::string visit(const CableMultiplex& multiplex) override { return "cable " + std::to_string(multiplex.symbol_rate()); }

    /// @inheritdoc
    std::string visit(const SatelliteMultiplex& multiplex) override
    {
        return std::string(multiplex.generation() == SatelliteGeneration::second ? "satellite2 " : "satellite ") + std::to_string(multiplex.symbol_rate());
    }

    /// @inheritdoc
    std::string visit(const AtscMultiplex& multiplex) override { return "atsc " + std::to_string(multiplex.frequency().hertz()); }
};

} // namespace

TEST_CASE("A list of mixed multiplexes answers each by its own kind", "[domain][multiplex]")
{
    const auto carrier = Frequency::from_hertz(546'000'000).value();
    std::vector<std::unique_ptr<Multiplex>> found;
    found.push_back(std::make_unique<TerrestrialMultiplex>(carrier, 8'000'000, std::nullopt));
    found.push_back(std::make_unique<CableMultiplex>(carrier, 6'900'000));
    found.push_back(std::make_unique<TerrestrialMultiplex>(carrier, 7'000'000, Plp::from(3).value()));
    found.push_back(std::make_unique<SatelliteMultiplex>(Frequency::from_hertz(11'766'000'000).value(), Polarisation::vertical, 29'900'000, SatelliteGeneration::second));
    found.push_back(std::make_unique<AtscMultiplex>(carrier));
    Describe describe;

    std::vector<std::string> said;
    for (const auto& multiplex : found) {
        said.push_back(multiplex->accept(describe));
    }

    CHECK(said
        == std::vector<std::string>{"terrestrial 8000000", "cable 6900000", "terrestrial 7000000 plp 3", "satellite2 29900000",
            "atsc 546000000"});
}

TEST_CASE("A first-generation multiplex names no pipe, and pipe zero is a pipe", "[domain][multiplex]")
{
    const auto carrier = Frequency::from_hertz(498'000'000).value();

    CHECK_FALSE(TerrestrialMultiplex(carrier, 8'000'000, std::nullopt).plp().has_value());
    CHECK(TerrestrialMultiplex(carrier, 8'000'000, Plp::from(0).value()).plp().has_value());
}

TEST_CASE("A second-generation terrestrial carrier need not select a pipe", "[domain][multiplex]")
{
    const auto carrier = Frequency::from_hertz(498'000'000).value();
    const TerrestrialMultiplex first(carrier, 8'000'000, std::nullopt);
    const TerrestrialMultiplex second(carrier, 8'000'000, std::nullopt, TerrestrialGeneration::second);
    const TerrestrialMultiplex selected(carrier, 8'000'000, Plp::from(0).value(), TerrestrialGeneration::first);
    CHECK(first.generation() == TerrestrialGeneration::first);
    CHECK(second.generation() == TerrestrialGeneration::second);
    CHECK_FALSE(second.plp());
    CHECK(selected.generation() == TerrestrialGeneration::second);
    CHECK(selected.plp()->value() == 0);
}

TEST_CASE("An incomplete multiplex implementation refuses a missing visitor dispatch", "[domain][multiplex]")
{
    /// @brief A multiplex that does not dispatch to a visitor.
    class IncompleteMultiplex final : public Multiplex {
    public:
        /// @brief Makes a multiplex.
        /// @param frequency The carrier.
        explicit IncompleteMultiplex(Frequency frequency) : Multiplex(frequency) {}

    private:
        /// @inheritdoc
        void dispatch_to(const DispatchBase&) const override {}
    } invalid(Frequency::from_hertz(546000000).value());
    Describe visitor;
    CHECK_THROWS_AS(invalid.accept(visitor), std::logic_error);
}

namespace {

/// @brief Answers with a value that cannot be copied.
class Boxing final : public MultiplexVisitor<std::unique_ptr<std::uint64_t>> {
public:
    /// @inheritdoc
    std::unique_ptr<std::uint64_t> visit(const TerrestrialMultiplex& multiplex) override { return std::make_unique<std::uint64_t>(multiplex.bandwidth_hertz()); }
    /// @inheritdoc
    std::unique_ptr<std::uint64_t> visit(const CableMultiplex& multiplex) override { return std::make_unique<std::uint64_t>(multiplex.symbol_rate()); }
    /// @inheritdoc
    std::unique_ptr<std::uint64_t> visit(const SatelliteMultiplex& multiplex) override { return std::make_unique<std::uint64_t>(multiplex.symbol_rate()); }
    /// @inheritdoc
    std::unique_ptr<std::uint64_t> visit(const AtscMultiplex& multiplex) override { return std::make_unique<std::uint64_t>(multiplex.frequency().hertz()); }
};

} // namespace

TEST_CASE("A visitor answers with a value that cannot be copied, once, from the member of its kind", "[domain][multiplex]")
{
    const auto carrier = Frequency::from_hertz(546'000'000).value();
    const TerrestrialMultiplex terrestrial(carrier, 8'000'000, std::nullopt);
    const CableMultiplex cable(carrier, 6'900'000);
    const SatelliteMultiplex satellite(carrier, Polarisation::left, 27'500'000, SatelliteGeneration::first);
    const AtscMultiplex atsc(carrier);
    Boxing boxing;

    CHECK(*terrestrial.accept(boxing) == 8'000'000);
    CHECK(*cable.accept(boxing) == 6'900'000);
    CHECK(*satellite.accept(boxing) == 27'500'000);
    CHECK(*atsc.accept(boxing) == 546'000'000);
}

TEST_CASE("A satellite multiplex keeps the polarisation and the generation it was made with", "[domain][multiplex]")
{
    const auto carrier = Frequency::from_hertz(11'766'000'000).value();

    for (const auto polarisation : {Polarisation::horizontal, Polarisation::vertical, Polarisation::left, Polarisation::right}) {
        const SatelliteMultiplex made(carrier, polarisation, 27'500'000, SatelliteGeneration::second);
        CHECK(made.polarisation() == polarisation);
        CHECK(made.generation() == SatelliteGeneration::second);
        CHECK(made.frequency() == carrier);
    }
}
