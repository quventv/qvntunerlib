#include <algorithm>
#include <array>
#include <cstddef>
#include <format>
#include <string>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "application/carrier_grammar.hpp"
#include "application/multiplex_key.hpp"

using namespace qvn;

TEST_CASE("Carrier grammar keeps the complete delivery parameters and legacy spelling", "[carrier]")
{
    const auto legacy = application::CarrierGrammar::parse("546000000");
    REQUIRE(legacy);
    const auto& terrestrial = dynamic_cast<const domain::TerrestrialMultiplex&>(*legacy->multiplex());
    CHECK(terrestrial.frequency().hertz() == 546000000);
    CHECK(terrestrial.bandwidth_hertz() == 8000000);
    CHECK_FALSE(terrestrial.plp());
    CHECK(terrestrial.generation() == domain::TerrestrialGeneration::first);
    const auto auto_t2 = application::CarrierGrammar::parse("t2:546000000");
    REQUIRE(auto_t2);
    const auto& selected_automatically = dynamic_cast<const domain::TerrestrialMultiplex&>(*auto_t2->multiplex());
    CHECK(selected_automatically.generation() == domain::TerrestrialGeneration::second);
    CHECK_FALSE(selected_automatically.plp());

    const auto named = application::CarrierGrammar::parse("t:177500000:7000000:255");
    REQUIRE(named);
    const auto& pipe = dynamic_cast<const domain::TerrestrialMultiplex&>(*named->multiplex());
    CHECK(pipe.bandwidth_hertz() == 7000000);
    REQUIRE(pipe.plp());
    CHECK(pipe.plp()->value() == 255);
    CHECK(pipe.generation() == domain::TerrestrialGeneration::second);

    const auto cable = application::CarrierGrammar::parse("c:450000000:6900000");
    REQUIRE(cable);
    CHECK(dynamic_cast<const domain::CableMultiplex&>(*cable->multiplex()).symbol_rate() == 6900000);

    const auto satellite = application::CarrierGrammar::parse("s:11700000000:v:27500000:2");
    REQUIRE(satellite);
    const auto& transpose = dynamic_cast<const domain::SatelliteMultiplex&>(*satellite->multiplex());
    CHECK(transpose.frequency().hertz() == 11700000000ULL);
    CHECK(transpose.polarisation() == domain::Polarisation::vertical);
    CHECK(transpose.symbol_rate() == 27500000);
    CHECK(transpose.generation() == domain::SatelliteGeneration::second);

    const auto atsc = application::CarrierGrammar::parse("a:573000000");
    REQUIRE(atsc);
    CHECK(dynamic_cast<const domain::AtscMultiplex&>(*atsc->multiplex()).frequency().hertz() == 573000000);
}

TEST_CASE("Carrier grammar refuses oversized, ambiguous and malformed fields", "[carrier]")
{
    constexpr std::array invalid{
        "", "t", "T:546000000", "t:0", "t:41999999", "a:12750000001", "t:-546000000",
        "t:+546000000", "t:546000000 ", "546000000junk", "t:546000000:", "t:546000000::0",
        "t:546000000:0", "t:546000000:4294967296", "t:546000000:8000000:256",
        "t:546000000:8000000:-1", "t:546000000:8000000:0:1", "c:450000000",
        "c:450000000:0", "c:450000000:4294967296", "c:450000000:6900000:0",
        "s:11700000000:z:27500000", "s:11700000000:h:27500000:3",
        "s:11700000000:h:0", "s:11700000000:h:27500000:2:1",
        "a:573000000:1", "18446744073709551616"
    };
    for (const auto* entry : invalid) {
        CAPTURE(entry);
        CHECK_FALSE(application::CarrierGrammar::parse(entry).has_value());
    }
    CHECK_FALSE(application::CarrierGrammar::parse(std::string(10000, '9')).has_value());
}

TEST_CASE("The widths of 1.712 and 10 MHz belong to the second generation alone", "[carrier]")
{
    for (const auto* second : {"t2:546000000:1712000", "t2:546000000:10000000", "t:546000000:10000000:1", "t:546000000:1712000:0"}) {
        CAPTURE(second);
        const auto parsed = application::CarrierGrammar::parse(second);
        REQUIRE(parsed);
        CHECK(dynamic_cast<const domain::TerrestrialMultiplex&>(*parsed->multiplex()).generation() == domain::TerrestrialGeneration::second);
    }
    for (const auto* first : {"t:546000000:1712000", "t:546000000:10000000"}) {
        CAPTURE(first);
        const auto refused = application::CarrierGrammar::parse(first);
        REQUIRE_FALSE(refused);
        CHECK(refused.error() == application::CarrierError::range);
    }
    for (const auto* common : {"t:546000000:5000000", "t:546000000:6000000", "t:546000000:7000000", "t:546000000:8000000"}) {
        CAPTURE(common);
        CHECK(application::CarrierGrammar::parse(common).has_value());
    }
}

TEST_CASE("Carrier errors name syntax, range and unregistered kinds without returning input", "[carrier]")
{
    const auto syntax = application::CarrierGrammar::parse("t:546000000:");
    const auto range = application::CarrierGrammar::parse("t:0");
    const auto missing = application::CarrierGrammar::parse("future:546000000");
    REQUIRE_FALSE(syntax);
    REQUIRE_FALSE(range);
    REQUIRE_FALSE(missing);
    CHECK(syntax.error() == application::CarrierError::syntax);
    CHECK(range.error() == application::CarrierError::range);
    CHECK(missing.error() == application::CarrierError::unknown_kind);
    CHECK(application::code_of(syntax.error()) == "carrier.syntax");
    CHECK(application::code_of(range.error()) == "carrier.range");
    CHECK(application::code_of(missing.error()) == "carrier.unknown_kind");
    const auto malformed_unknown = application::CarrierGrammar::parse("future:not-a-number");
    REQUIRE_FALSE(malformed_unknown);
    CHECK(malformed_unknown.error() == application::CarrierError::unknown_kind);
}

TEST_CASE("Satellite polarisation accepts all case variants without conflating them", "[carrier]")
{
    const std::array pairs{
        std::pair{"s:11700000000:h:27500000", "s:11700000000:H:27500000"},
        std::pair{"s:11700000000:v:27500000", "s:11700000000:V:27500000"},
        std::pair{"s:11700000000:l:27500000", "s:11700000000:L:27500000"},
        std::pair{"s:11700000000:r:27500000", "s:11700000000:R:27500000"},
    };
    application::MultiplexKeyReader identity;
    std::vector<application::MultiplexKey> keys;
    for (const auto& [lower, upper] : pairs) {
        const auto first = application::CarrierGrammar::parse(lower);
        const auto second = application::CarrierGrammar::parse(upper);
        REQUIRE(first);
        REQUIRE(second);
        const auto key = identity.read(*first->multiplex());
        CHECK(key == identity.read(*second->multiplex()));
        CHECK(std::ranges::find(keys, key) == keys.end());
        keys.push_back(key);
    }
}

TEST_CASE("Explicit plans deduplicate equivalent spellings but keep different carriers and pipes", "[carrier]")
{
    const std::array<std::string, 7> entries{
        "546000000", "t:546000000", "t:546000000:8000000", "t:546000000:8000000:0",
        "c:546000000:6900000", "c:546000000:6900001", "a:546000000"
    };
    const auto plan = application::ExplicitCarrierPlan::parse(entries);
    REQUIRE(plan);
    REQUIRE(plan->carriers().size() == 5);
    REQUIRE(plan->groups().size() == 5);
    for (const auto& group : plan->groups()) { CHECK(group.candidates().size() == 1); }
    const std::array<std::string, 2> malformed{"546000000", "x:546000000"};
    CHECK_FALSE(application::ExplicitCarrierPlan::parse(malformed).has_value());
}

namespace {

/// @brief Supplies a grammar spelling for each multiplex leaf.
class CarrierSpelling final : public domain::MultiplexVisitor<std::string_view> {
public:
    /// @inheritdoc
    std::string_view visit(const domain::TerrestrialMultiplex&) override { return "t:546000000"; }

    /// @inheritdoc
    std::string_view visit(const domain::CableMultiplex&) override { return "c:546000000:6900000"; }

    /// @inheritdoc
    std::string_view visit(const domain::SatelliteMultiplex&) override { return "s:11700000000:v:27500000:2"; }

    /// @inheritdoc
    std::string_view visit(const domain::AtscMultiplex&) override { return "a:546000000"; }
};

} // namespace

TEST_CASE("Every multiplex leaf has a carrier spelling that recreates its identity", "[carrier][contract]")
{
    const auto terrestrial = domain::Frequency::from_hertz(546000000).value();
    const auto satellite = domain::Frequency::from_hertz(11700000000ULL).value();
    const std::array<std::shared_ptr<const domain::Multiplex>, 4> leaves{
        std::make_shared<domain::TerrestrialMultiplex>(terrestrial, 8000000, std::nullopt),
        std::make_shared<domain::CableMultiplex>(terrestrial, 6900000),
        std::make_shared<domain::SatelliteMultiplex>(satellite, domain::Polarisation::vertical, 27500000, domain::SatelliteGeneration::second),
        std::make_shared<domain::AtscMultiplex>(terrestrial),
    };
    CarrierSpelling spelling;
    application::MultiplexKeyReader identity;
    for (const auto& leaf : leaves) {
        const auto parsed = application::CarrierGrammar::parse(leaf->accept(spelling));
        REQUIRE(parsed);
        CHECK(identity.read(*parsed->multiplex()) == identity.read(*leaf));
    }
}

TEST_CASE("A carrier is written in the full spelling, which reads back to the same carrier", "[carrier][text]")
{
    const std::array<std::pair<const char*, const char*>, 11> samples{{
        {"546000000", "t:546000000:8000000"}, {"t:474000000:7000000", "t:474000000:7000000"}, {"t2:546000000", "t2:546000000:8000000"},
        {"t2:546000000:8000000:1", "t2:546000000:8000000:1"}, {"t:177500000:7000000:255", "t2:177500000:7000000:255"}, {"c:306000000:6875000", "c:306000000:6875000"},
        {"s:11700000000:H:27500000", "s:11700000000:h:27500000"}, {"s:11700000000:v:22000000:2", "s:11700000000:v:22000000:2"},
        {"s:11700000000:L:22000000", "s:11700000000:l:22000000"}, {"s:11700000000:r:22000000:2", "s:11700000000:r:22000000:2"}, {"a:177000000", "a:177000000"}}};
    for (const auto& [given, written] : samples) {
        INFO(given);
        const auto parsed = application::CarrierGrammar::parse(given);
        REQUIRE(parsed);
        CHECK(parsed->text() == written);
        const auto again = application::CarrierGrammar::parse(parsed->text());
        REQUIRE(again);
        CHECK(again->text() == written);
        CHECK(application::MultiplexKeyReader().read(*again->multiplex()) == application::MultiplexKeyReader().read(*parsed->multiplex()));
    }
}

TEST_CASE("A list of chosen carriers keeps its order, and refuses none, too many, a tuning twice and any carrier outside the grammar", "[carrier][choose]")
{
    using application::CarrierError;
    using application::ExplicitCarrierPlan;
    const auto kept = ExplicitCarrierPlan::choose(std::vector<std::string>{"600000000", "t2:546000000", "a:177000000"});
    REQUIRE(kept);
    const auto groups = kept->groups();
    REQUIRE(groups.size() == 3);
    CHECK(groups[0].candidates().front()->frequency().hertz() == 600000000);
    CHECK(groups[1].candidates().front()->frequency().hertz() == 546000000);

    const auto refused = [](std::vector<std::string> entries) {
        const auto chosen = ExplicitCarrierPlan::choose(entries);
        REQUIRE_FALSE(chosen);
        return chosen.error();
    };
    CHECK(refused({}) == CarrierError::count);
    CHECK(refused(std::vector<std::string>(ExplicitCarrierPlan::most + 1, "546000000")) == CarrierError::count);
    CHECK(refused({"546000000", "t:546000000:8000000"}) == CarrierError::duplicate);
    CHECK(refused({"546000000", "546000000"}) == CarrierError::duplicate);
    CHECK(refused({"546000000", "abc"}) == CarrierError::syntax);
    CHECK(refused({"x:546000000"}) == CarrierError::unknown_kind);
    CHECK(refused({"546000000", "t:546000000:9000000"}) == CarrierError::range);

    std::vector<std::string> most;
    for (std::size_t at = 0; at < ExplicitCarrierPlan::most; ++at) { most.push_back(std::to_string(474'000'000 + at * 8'000'000)); }
    CHECK(ExplicitCarrierPlan::choose(most));
    CHECK(refused({"546000000", "546000000", "abc"}) == CarrierError::duplicate);
}

TEST_CASE("Every spelling the grammar accepts is written back in a spelling it accepts again, for the same carrier and the same text", "[carrier][text][property]")
{
    std::vector<std::string> spellings;
    for (const auto* kind : {"t", "t2"}) {
        for (const auto width : {1'712'000U, 5'000'000U, 6'000'000U, 7'000'000U, 8'000'000U, 10'000'000U}) {
            spellings.push_back(std::format("{}:546000000:{}", kind, width));
            for (const auto pipe : {0, 1, 7, 255}) { spellings.push_back(std::format("{}:546000000:{}:{}", kind, width, pipe)); }
        }
    }
    for (const auto letter : {"h", "H", "v", "V", "l", "L", "r", "R"}) {
        for (const auto rate : {1'000'000U, 22'000'000U, 27'500'000U}) {
            spellings.push_back(std::format("s:11700000000:{}:{}", letter, rate));
            spellings.push_back(std::format("s:11700000000:{}:{}:2", letter, rate));
        }
    }
    for (const auto rate : {1'000'000U, 6'875'000U, 7'000'000U}) { spellings.push_back(std::format("c:306000000:{}", rate)); }
    spellings.push_back("a:177000000");
    spellings.push_back("546000000");

    std::size_t accepted = 0;
    for (const auto& spelling : spellings) {
        INFO(spelling);
        const auto first = application::CarrierGrammar::parse(spelling);
        if (!first) {
            // Refused for its value, never its shape.
            CHECK(first.error() != application::CarrierError::syntax);
            continue;
        }
        ++accepted;
        const auto text = first->text();
        const auto second = application::CarrierGrammar::parse(text);
        REQUIRE(second);
        CHECK(second->text() == text);
        CHECK(application::MultiplexKeyReader().read(*second->multiplex()) == application::MultiplexKeyReader().read(*first->multiplex()));
    }
    // Both outcomes occur, so the property is not vacuous.
    CHECK(accepted > spellings.size() / 2);
    CHECK(accepted < spellings.size());
}