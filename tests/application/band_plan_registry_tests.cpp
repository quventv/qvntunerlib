#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <set>
#include <string>

#include "application/band_plan_registry.hpp"
#include "application/european_band_plan.hpp"
#include "application/multiplex_key.hpp"

using namespace qvn;
using application::BandPlanError;
using application::BandPlanRegistry;

namespace {

constexpr std::string_view one_block = "474000000/8000000*1";

std::vector<application::MultiplexKey> keys_of(const application::CarrierPlan& plan)
{
    application::MultiplexKeyReader reader;
    std::vector<application::MultiplexKey> keys;
    for (const auto& carrier : plan.carriers()) { keys.push_back(reader.read(*carrier)); }
    return keys;
}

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
    CHECK(names == std::vector<std::string_view>{"europe", "uk", "france", "botswana", "usa"});
    CHECK(std::set<std::string_view>(names.begin(), names.end()).size() == names.size());
    for (const auto name : names) {
        const auto plan = registry.make(name);
        REQUIRE(plan);
        CHECK_FALSE((*plan)->groups().empty());
    }
}

TEST_CASE("The europe entry is the plan the host used before tables existed", "[band][registry]")
{
    const auto plan = BandPlanRegistry::embedded().make("europe");
    REQUIRE(plan);
    const application::EuropeanBandPlan european;
    CHECK(keys_of(**plan) == keys_of(european));
    CHECK((*plan)->groups().size() == 36);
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
    const auto kinds = BandPlanRegistry::kinds();
    REQUIRE_FALSE(kinds.empty());
    CHECK(std::set<std::string_view>(kinds.begin(), kinds.end()).size() == kinds.size());
    for (const auto kind : kinds) {
        const auto parsed = BandPlanRegistry::parse("x " + std::string(kind) + " " + std::string(one_block));
        INFO(kind);
        REQUIRE(parsed);
        const auto plan = parsed->make("x");
        REQUIRE(plan);
        CHECK((*plan)->groups().size() == 1);
    }
}

TEST_CASE("Every kind the compiled table names is one the registry lists", "[band][registry]")
{
    // A table line naming an unlisted kind is refused, so parsing the compiled table already proves it.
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
