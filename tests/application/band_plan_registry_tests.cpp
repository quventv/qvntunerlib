#include <algorithm>
#include <chrono>
#include <map>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "../support/precondition_trap.hpp"
#include "application/band_plan_registry.hpp"
#include "application/multiplex_key.hpp"

using namespace qvn;
using application::BandPlanError;
using application::BandPlanRegistry;

namespace {

/// @brief A block of one channel, which any kind of plan reads.
constexpr std::string_view one_block = "474000000/8000000*1";

/// @brief Parses a table that must be refused.
/// @param text The table.
/// @return The error of the refusal.
BandPlanError refusal_of(const std::string& text)
{
    const auto parsed = BandPlanRegistry::parse(text);
    REQUIRE_FALSE(parsed);
    return parsed.error().error;
}

} // namespace

TEST_CASE("The compiled table names each region once and resolves every name", "[band][registry]")
{
    const auto registry = BandPlanRegistry::embedded();
    const auto names = registry.names();
    CHECK(names == std::vector<std::string_view>{"europe", "uk", "france", "usa"});
    CHECK(std::set<std::string_view>(names.begin(), names.end()).size() == names.size());
    for (const auto name : names) {
        const auto plan = registry.make(name);
        REQUIRE(plan);
        CHECK_FALSE((*plan)->groups().empty());
    }
}

TEST_CASE("The europe entry groups two delivery alternatives at each of 36 frequencies", "[band][registry]")
{
    const auto plan = BandPlanRegistry::embedded().make("europe");
    REQUIRE(plan);
    const auto groups = (*plan)->groups();
    REQUIRE(groups.size() == 36);
    std::set<application::MultiplexKey> seen;
    application::MultiplexKeyReader reader;
    for (std::size_t at = 0; at < groups.size(); ++at) {
        const auto candidates = groups[at].candidates();
        REQUIRE(candidates.size() == 2);
        const auto expected = at < 8 ? 177500000ULL + at * 7000000ULL : 474000000ULL + (at - 8) * 8000000ULL;
        for (std::size_t candidate = 0; candidate < candidates.size(); ++candidate) {
            const auto& mux = dynamic_cast<const domain::TerrestrialMultiplex&>(*candidates[candidate]);
            CHECK(mux.frequency().hertz() == expected);
            CHECK(mux.bandwidth_hertz() == (at < 8 ? 7000000u : 8000000u));
            CHECK(mux.generation() == (candidate == 0 ? domain::TerrestrialGeneration::first : domain::TerrestrialGeneration::second));
            CHECK_FALSE(mux.plp());
            CHECK(seen.insert(reader.read(mux)).second);
        }
    }
    CHECK(groups.back().candidates().front()->frequency().hertz() == 690000000);
    CHECK((*plan)->carriers().size() == 72);
}

TEST_CASE("A carrier group cannot hide a different frequency behind its band entry", "[band][registry]")
{
    const auto one = std::make_shared<domain::TerrestrialMultiplex>(domain::Frequency::from_hertz(546000000).value(), 8000000, std::nullopt);
    const auto other = std::make_shared<domain::TerrestrialMultiplex>(domain::Frequency::from_hertz(554000000).value(), 8000000, std::nullopt);
    const qvn::testing::PreconditionTrap trap;
    CHECK_THROWS_AS(application::CarrierAlternatives(nullptr), qvn::testing::PreconditionViolation);
    CHECK_THROWS_AS(application::CarrierAlternatives(one, {other}), qvn::testing::PreconditionViolation);
    CHECK_NOTHROW(application::CarrierAlternatives(one, {one}));
}

TEST_CASE("The usa entry covers VHF 2 to 13 and UHF 14 to 36 as ATSC", "[band][registry]")
{
    const auto plan = BandPlanRegistry::embedded().make("usa");
    REQUIRE(plan);
    const auto groups = (*plan)->groups();
    REQUIRE(groups.size() == 35);
    CHECK(groups.front().candidates().front()->frequency().hertz() == 57'000'000);
    CHECK(groups.back().candidates().front()->frequency().hertz() == 605'000'000);
    for (const auto& group : groups) {
        REQUIRE(group.candidates().size() == 1);
        CHECK(dynamic_cast<const domain::AtscMultiplex*>(group.candidates().front().get()) != nullptr);
    }
}

TEST_CASE("A name that is not in the table is refused, whatever its spelling", "[band][registry]")
{
    const auto registry = BandPlanRegistry::embedded();
    for (const std::string_view name : {"", "Europe", "europe ", " europe", "eu", "usa\n", "euro"}) {
        const auto plan = registry.make(name);
        REQUIRE_FALSE(plan);
        CHECK(plan.error() == BandPlanError::unknown_plan);
    }
}

TEST_CASE("Every kind a table may name makes a plan", "[band][registry]")
{
    const std::map<std::string_view, std::string_view> samples{
        {"terrestrial", one_block}, {"atsc", one_block}, {"cable", "474000000/8000000*1 symbols=6900000"}};
    const auto kinds = BandPlanRegistry::kinds();
    REQUIRE_FALSE(kinds.empty());
    CHECK(std::set<std::string_view>(kinds.begin(), kinds.end()).size() == kinds.size());
    CHECK(samples.size() == kinds.size());
    for (const auto kind : kinds) {
        INFO(kind);
        REQUIRE(samples.contains(kind));
        const auto parsed = BandPlanRegistry::parse("x " + std::string(kind) + " " + std::string(samples.at(kind)));
        REQUIRE(parsed);
        const auto plan = parsed->make("x");
        REQUIRE(plan);
        CHECK((*plan)->groups().size() == 1);
    }
}

TEST_CASE("Every kind the compiled table names is one the registry lists", "[band][registry]")
{
    CHECK_NOTHROW(BandPlanRegistry::embedded());
    CHECK(BandPlanRegistry::parse("x unlisted " + std::string(one_block)).error().error == BandPlanError::unknown_kind);
}

TEST_CASE("A table replaces the compiled one wholly", "[band][registry]")
{
    const auto parsed = BandPlanRegistry::parse("# mine\nlocal terrestrial 474000000/8000000*2  # two channels\r\n\tother\tatsc\t473000000/6000000*1");
    REQUIRE(parsed);
    CHECK(parsed->names() == std::vector<std::string_view>{"local", "other"});
    CHECK((*parsed->make("local"))->groups().size() == 2);
    CHECK_FALSE(parsed->make("europe"));
}

TEST_CASE("A table line is refused with its number and the reason", "[band][registry]")
{
    struct Case {
        std::string text;
        BandPlanError error;
        std::size_t line;
    };
    const auto bad = GENERATE(
        Case{"a", BandPlanError::syntax, 1}, Case{"a terrestrial", BandPlanError::syntax, 1},
        Case{"A terrestrial 474000000/8000000*1", BandPlanError::syntax, 1},
        Case{"-a terrestrial 474000000/8000000*1", BandPlanError::syntax, 1},
        Case{"a_b terrestrial 474000000/8000000*1", BandPlanError::syntax, 1},
        Case{std::string(33, 'a') + " terrestrial 474000000/8000000*1", BandPlanError::syntax, 1},
        Case{"a dvbx 474000000/8000000*1", BandPlanError::unknown_kind, 1},
        Case{"a Terrestrial 474000000/8000000*1", BandPlanError::unknown_kind, 1},
        Case{"a terrestrial 474000000", BandPlanError::syntax, 1},
        Case{"a terrestrial 474000000/8000000", BandPlanError::syntax, 1},
        Case{"a terrestrial 474000000*1/8000000", BandPlanError::syntax, 1},
        Case{"a terrestrial /8000000*1", BandPlanError::syntax, 1},
        Case{"a terrestrial 474000000/*1", BandPlanError::syntax, 1},
        Case{"a terrestrial 474000000/8000000*", BandPlanError::syntax, 1},
        Case{"a terrestrial 474000000/8000000*1x", BandPlanError::syntax, 1},
        Case{"a terrestrial -474000000/8000000*1", BandPlanError::syntax, 1},
        Case{"a terrestrial +474000000/8000000*1", BandPlanError::syntax, 1},
        Case{"a terrestrial 474 000000/8000000*1", BandPlanError::syntax, 1},
        Case{"a terrestrial 474000000/8000000*1*2", BandPlanError::syntax, 1},
        Case{"a terrestrial 474000000/8000000/2*1", BandPlanError::syntax, 1},
        Case{std::string("a terrestrial 474000000/8000000*1") + '\0', BandPlanError::syntax, 1},
        Case{"a terrestrial \xC3\x28/8000000*1", BandPlanError::syntax, 1},
        Case{"a terrestrial 18446744073709551616/8000000*1", BandPlanError::range, 1},
        Case{"a terrestrial 474000000/4294967296*1", BandPlanError::range, 1},
        Case{"a terrestrial 474000000/8000000*4294967296", BandPlanError::range, 1},
        Case{"a terrestrial 474000000/8000000*0", BandPlanError::range, 1},
        Case{"a terrestrial 474000000/1699999*1", BandPlanError::range, 1},
        Case{"a terrestrial 12750000001/8000000*1", BandPlanError::range, 1},
        Case{"\n# note\n\n a terrestrial 474000000/8000000*0\n", BandPlanError::range, 4},
        Case{"a terrestrial 474000000/8000000*1\r\nb terrestrial bad\r\n", BandPlanError::syntax, 2},
        Case{"a terrestrial 474000000/8000000*1\na atsc 473000000/6000000*1\n", BandPlanError::duplicate_name, 2});
    INFO(bad.text);
    const auto parsed = BandPlanRegistry::parse(bad.text);
    REQUIRE_FALSE(parsed);
    CHECK(parsed.error().error == bad.error);
    CHECK(parsed.error().line == bad.line);
}

TEST_CASE("A cable line offers each symbol rate on each channel in the order listed", "[band][registry][cable]")
{
    const auto swapped = BandPlanRegistry::parse("kabel cable symbols=6900000,6875000 114000000/8000000*2 130000000/8000000*1");
    REQUIRE(swapped);
    const auto groups = (*swapped->make("kabel"))->groups();
    REQUIRE(groups.size() == 3);
    const std::uint64_t expected[]{114'000'000, 122'000'000, 130'000'000};
    for (std::size_t at = 0; at < groups.size(); ++at) {
        const auto candidates = groups[at].candidates();
        REQUIRE(candidates.size() == 2);
        const auto& first = dynamic_cast<const domain::CableMultiplex&>(*candidates[0]);
        const auto& second = dynamic_cast<const domain::CableMultiplex&>(*candidates[1]);
        CHECK(first.frequency().hertz() == expected[at]);
        CHECK(second.frequency().hertz() == expected[at]);
        CHECK(first.symbol_rate() == 6'900'000);
        CHECK(second.symbol_rate() == 6'875'000);
    }
}

TEST_CASE("A symbols option is refused where the kind or the list does not take it", "[band][registry][cable]")
{
    struct Case {
        std::string text;
        BandPlanError error;
    };
    const auto bad = GENERATE(
        Case{"a cable 474000000/8000000*1", BandPlanError::syntax},
        Case{"a terrestrial 474000000/8000000*1 symbols=6900000", BandPlanError::syntax},
        Case{"a atsc 473000000/6000000*1 symbols=6900000", BandPlanError::syntax},
        Case{"a cable 474000000/8000000*1 symbols=", BandPlanError::syntax},
        Case{"a cable 474000000/8000000*1 symbols=6900000,", BandPlanError::syntax},
        Case{"a cable 474000000/8000000*1 symbols=,6900000", BandPlanError::syntax},
        Case{"a cable 474000000/8000000*1 symbols=6900000,,6875000", BandPlanError::syntax},
        Case{"a cable 474000000/8000000*1 symbols=69e5", BandPlanError::syntax},
        Case{"a cable 474000000/8000000*1 symbols=-1", BandPlanError::syntax},
        Case{"a cable 474000000/8000000*1 symbols=6900000 symbols=6875000", BandPlanError::syntax},
        Case{"a cable 474000000/8000000*1 speed=6900000", BandPlanError::syntax},
        Case{"a cable 474000000/8000000*1 =6900000", BandPlanError::syntax},
        Case{"a cable 474000000/8000000*1 symbols=4294967296", BandPlanError::range},
        Case{"a cable 474000000/8000000*1 symbols=0", BandPlanError::range},
        Case{"a cable 474000000/8000000*1 symbols=8000000", BandPlanError::range},
        Case{"a cable 474000000/8000000*1 symbols=6900000,6900000", BandPlanError::range},
        Case{"a cable 474000000/8000000*1 114000000/6000000*1 symbols=6900000", BandPlanError::range},
        Case{"a cable 474000000/8000000*1 symbols=1,2,3,4,5,6,7,8,9", BandPlanError::range});
    INFO(bad.text);
    const auto parsed = BandPlanRegistry::parse(bad.text);
    REQUIRE_FALSE(parsed);
    CHECK(parsed.error().error == bad.error);
    CHECK(parsed.error().line == 1);
}

TEST_CASE("A cable line takes the most rates a plan admits and a rate just under the width", "[band][registry][cable]")
{
    const auto parsed = BandPlanRegistry::parse("a cable 474000000/8000000*1 symbols=7999999,1,2,3,4,5,6,7");
    REQUIRE(parsed);
    CHECK((*parsed->make("a"))->groups().front().candidates().size() == 8);
}

TEST_CASE("Every kind refuses an option it does not read and one that has no value or no key", "[band][registry]")
{
    const std::map<std::string_view, std::string_view> samples{
        {"terrestrial", one_block}, {"atsc", one_block}, {"cable", "474000000/8000000*1 symbols=6900000"}};
    for (const auto kind : BandPlanRegistry::kinds()) {
        INFO(kind);
        const auto line = "x " + std::string(kind) + " " + std::string(samples.at(kind));
        CHECK(BandPlanRegistry::parse(line));
        for (const auto extra : {" bogus=1", " bogus=", " =1", " bogus"}) {
            INFO(extra);
            const auto parsed = BandPlanRegistry::parse(line + extra);
            REQUIRE_FALSE(parsed);
            CHECK(parsed.error().error == BandPlanError::syntax);
            CHECK(parsed.error().line == 1);
        }
    }
}

TEST_CASE("A table without a plan is empty, however much it holds", "[band][registry]")
{
    for (const std::string text : {"", "\n", "# only a comment", "  \t \r\n# a\n\n   # b\n"}) {
        const auto parsed = BandPlanRegistry::parse(text);
        REQUIRE_FALSE(parsed);
        CHECK(parsed.error().error == BandPlanError::empty);
        CHECK(parsed.error().line == 0);
    }
}

TEST_CASE("A table keeps to its size, plan and block limits", "[band][registry]")
{
    CHECK(refusal_of(std::string(BandPlanRegistry::max_text_bytes + 1, '#')) == BandPlanError::too_large);
    CHECK(refusal_of(std::string(BandPlanRegistry::max_text_bytes, '#')) == BandPlanError::empty);

    std::string plans;
    for (std::size_t at = 0; at < BandPlanRegistry::max_plans; ++at) {
        plans += "p" + std::to_string(at) + " terrestrial " + std::string(one_block) + "\n";
    }
    const auto full = BandPlanRegistry::parse(plans);
    REQUIRE(full);
    CHECK(full->names().size() == BandPlanRegistry::max_plans);
    const auto over = BandPlanRegistry::parse(plans + "extra terrestrial " + std::string(one_block));
    REQUIRE_FALSE(over);
    CHECK(over.error().error == BandPlanError::too_large);
    CHECK(over.error().line == BandPlanRegistry::max_plans + 1);

    std::string blocks = "wide terrestrial";
    for (int at = 0; at < 16; ++at) { blocks += " " + std::string(one_block); }
    CHECK(BandPlanRegistry::parse(blocks));
    CHECK(refusal_of(blocks + " " + std::string(one_block)) == BandPlanError::range);

    CHECK(BandPlanRegistry::parse(std::string(32, 'a') + " terrestrial " + std::string(one_block)));
}

TEST_CASE("One bad line refuses the table, leaving no part of it", "[band][registry]")
{
    CHECK(refusal_of("ok terrestrial " + std::string(one_block) + "\nbad terrestrial 1/2*3\n") == BandPlanError::range);
}

TEST_CASE("Band plan errors carry distinct stable codes", "[band][registry]")
{
    std::set<std::string_view> codes;
    for (const auto error : {BandPlanError::syntax, BandPlanError::range, BandPlanError::unknown_kind, BandPlanError::duplicate_name,
             BandPlanError::unknown_plan, BandPlanError::empty, BandPlanError::too_large}) {
        CHECK(code_of(error).starts_with("band_plan."));
        codes.insert(code_of(error));
    }
    CHECK(codes.size() == 7);
}

TEST_CASE("The compiled table describes each plan: title, countries, systems and the groups and candidates a scan visits", "[band][registry][summary]")
{
    const auto summaries = BandPlanRegistry::embedded().summaries();
    REQUIRE(summaries.size() == 4);
    const auto& europe = summaries[0];
    CHECK(europe.name == "europe");
    CHECK(europe.description.title == "Europe, DVB-T and DVB-T2");
    CHECK(std::ranges::is_sorted(europe.description.countries));
    for (const auto* country : {"IT", "DE", "ES", "FR"}) { CHECK(std::ranges::find(europe.description.countries, country) != europe.description.countries.end()); }
    CHECK(europe.deliveries == std::vector{application::MultiplexDelivery::dvb_t, application::MultiplexDelivery::dvb_t2});
    CHECK(europe.groups == 36);
    CHECK(europe.candidates == 72);
    CHECK(europe.worst_case(std::chrono::milliseconds(8000)) == std::chrono::seconds(576));
    CHECK(summaries[1].description.countries == std::vector<std::string>{"GB"});
    CHECK(summaries[2].description.countries == std::vector<std::string>{"FR"});
    const auto& usa = summaries[3];
    CHECK(usa.description.title == "United States, ATSC");
    CHECK(usa.deliveries == std::vector{application::MultiplexDelivery::atsc});
    CHECK(usa.groups == 35);
    CHECK(usa.candidates == 35);
    CHECK(usa.worst_case(std::chrono::milliseconds(8000)) == std::chrono::seconds(280));
}

TEST_CASE("The estimate rounds up to whole seconds and does not overflow on the longest lock wait", "[band][registry][summary]")
{
    const application::PlanSummary summary{"p", {"p", {}}, {}, 1, 3};
    CHECK(summary.worst_case(std::chrono::milliseconds(1)) == std::chrono::seconds(1));
    CHECK(summary.worst_case(std::chrono::milliseconds(1000)) == std::chrono::seconds(3));
    CHECK(summary.worst_case(std::chrono::milliseconds(60000)) == std::chrono::seconds(180));
    CHECK(application::PlanSummary{"p", {"p", {}}, {}, 0, 0}.worst_case(std::chrono::milliseconds(8000)) == std::chrono::seconds(0));
}

TEST_CASE("A plan line without title or countries takes its name as title and names no country", "[band][registry][summary]")
{
    const auto registry = BandPlanRegistry::parse("lab terrestrial " + std::string(one_block) + "\n");
    REQUIRE(registry);
    const auto summaries = registry->summaries();
    REQUIRE(summaries.size() == 1);
    CHECK(summaries[0].description.title == "lab");
    CHECK(summaries[0].description.countries.empty());
}

TEST_CASE("A title and a list of countries are read, the countries sorted, and a bad one refuses the line", "[band][registry][summary]")
{
    const auto parsed = BandPlanRegistry::parse("lab terrestrial " + std::string(one_block) + " title=A_B,_C countries=SE,AT,IT\n");
    REQUIRE(parsed);
    const auto summary = parsed->summaries().front();
    CHECK(summary.description.title == "A B, C");
    CHECK(summary.description.countries == std::vector<std::string>{"AT", "IT", "SE"});

    const auto line = [](const std::string& options) { return "lab terrestrial " + std::string(one_block) + " " + options + "\n"; };
    for (const auto* refused : {"countries=it", "countries=ITA", "countries=I", "countries=IT,IT", "countries=IT,", "countries=,IT", "countries=IT,,DE", "countries=I1", "countries=\xC3\x80X"}) {
        INFO(refused);
        CHECK(refusal_of(line(refused)) == BandPlanError::syntax);
    }
    CHECK(refusal_of(line("title=" + std::string(65, 'a'))) == BandPlanError::syntax);
    CHECK(BandPlanRegistry::parse(line("title=" + std::string(64, 'a'))));
    CHECK(refusal_of(line("title=a\x01" "b")) == BandPlanError::syntax);
    CHECK(refusal_of(line("title=\xC3\xA8")) == BandPlanError::syntax);

    std::string many = "countries=";
    for (char first = 'A'; first <= 'C'; ++first) {
        for (char second = 'A'; second <= 'Z'; ++second) { many += std::string{first, second} + ","; }
    }
    many.pop_back();
    CHECK(refusal_of(line(many)) == BandPlanError::syntax);
}

TEST_CASE("A table the host reads is described as the compiled one is, once, and a copy of the registry describes the same", "[band][registry][summary]")
{
    const auto parsed = BandPlanRegistry::parse("local terrestrial 474000000/8000000*2 title=Local countries=IT,CH\nother atsc 473000000/6000000*1");
    REQUIRE(parsed);

    const auto first = parsed->summaries();
    const auto copy = *parsed;
    const auto second = copy.summaries();

    REQUIRE(first.size() == 2);
    CHECK(first[0].name == "local");
    CHECK(first[0].groups == 2);
    // Two channels, each tried as T and T2.
    CHECK(first[0].candidates == 4);
    CHECK(first[0].description.countries == std::vector<std::string>{"CH", "IT"});
    CHECK(first[1].deliveries == std::vector{application::MultiplexDelivery::atsc});
    CHECK(second.size() == first.size());
    CHECK(second[0].groups == first[0].groups);
    CHECK(second[1].candidates == first[1].candidates);
    // Describing a plan leaves what it visits alone.
    CHECK(copy.make("local").value()->groups().size() == 2);
}