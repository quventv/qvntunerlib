#include <expected>
#include <string>
#include <string_view>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "application/plan_options.hpp"

using namespace qvn::application;

namespace {

/// @brief Reads the options of a line of a plan table.
/// @param fields The fields.
/// @return The options, or the refusal.
std::expected<PlanOptions, BandPlanError> options_of(const std::vector<std::string_view>& fields)
{
    return PlanOptions::parse(fields);
}

} // namespace

TEST_CASE("Options are read by key and the unread ones are named in line order", "[band][options]")
{
    auto options = options_of({"symbols=6900000", "plp=1", "a=b=c"});
    REQUIRE(options);
    CHECK(options->unread() == std::vector<std::string_view>{"symbols", "plp", "a"});
    CHECK(options->take("plp") == "1");
    CHECK(options->take("a") == "b=c");
    CHECK(options->unread() == std::vector<std::string_view>{"symbols"});
    CHECK(options->take("plp") == "1");
    CHECK_FALSE(options->take("missing"));
    CHECK_FALSE(options->take("symbol"));
    CHECK_FALSE(options->take("symbols="));
    CHECK(options->take("symbols") == "6900000");
    CHECK(options->unread().empty());
}

TEST_CASE("A line without options has nothing unread", "[band][options]")
{
    auto options = options_of({});
    REQUIRE(options);
    CHECK(options->unread().empty());
    CHECK_FALSE(options->take("symbols"));
}

TEST_CASE("An option field is refused when it lacks a key, a text or a plain key, or repeats one", "[band][options]")
{
    const auto bad = GENERATE(as<std::vector<std::string_view>>{}, std::vector<std::string_view>{"=1"},
        std::vector<std::string_view>{"key="}, std::vector<std::string_view>{"key"}, std::vector<std::string_view>{"="},
        std::vector<std::string_view>{"Key=1"}, std::vector<std::string_view>{"k3y=1"}, std::vector<std::string_view>{"a-b=1"},
        std::vector<std::string_view>{"a=1", "a=2"}, std::vector<std::string_view>{"a=1", "b=2", "a="});
    const auto parsed = options_of(bad);
    REQUIRE_FALSE(parsed);
    CHECK(parsed.error() == BandPlanError::syntax);
}

TEST_CASE("Options keep to their count and text limits", "[band][options]")
{
    const std::string longest(PlanOptions::max_text_length, '1');
    const std::string too_long(PlanOptions::max_text_length + 1, '1');
    const auto fit = "a=" + longest;
    const auto over = "a=" + too_long;
    CHECK(options_of({fit}));
    CHECK(options_of({over}).error() == BandPlanError::range);

    std::vector<std::string> keyed;
    for (std::size_t at = 0; at <= PlanOptions::max_options; ++at) { keyed.push_back(std::string(1, char('a' + at)) + "=1"); }
    const std::vector<std::string_view> eight(keyed.begin(), keyed.begin() + PlanOptions::max_options);
    const std::vector<std::string_view> nine(keyed.begin(), keyed.end());
    CHECK(options_of(eight));
    CHECK(options_of(nine).error() == BandPlanError::range);
}
