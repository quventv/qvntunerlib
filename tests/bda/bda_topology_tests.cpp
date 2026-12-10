#include <set>
#include <string_view>

#include <catch2/catch_test_macros.hpp>

#include "adapters/bda/bda_topology.hpp"

using namespace qvn::adapters;

TEST_CASE("Every step of a topology reading has a name of its own", "[bda][topology]")
{
    std::set<std::string_view> names;
    for (const auto step : {BdaTopologyStep::display_name, BdaTopologyStep::bind_context, BdaTopologyStep::parse_name, BdaTopologyStep::bind_filter,
             BdaTopologyStep::topology_interface, BdaTopologyStep::node_types}) {
        CHECK(names.insert(code_of(step)).second);
    }
    CHECK(names.size() == 6);
}

TEST_CASE("An empty device path fails at the first step with the invalid argument result", "[bda][topology]")
{
    const auto read = BdaTopologyReader().read("");

    REQUIRE_FALSE(read.has_value());
    CHECK(read.error().step == BdaTopologyStep::display_name);
    CHECK(read.error().result != 0);
}
