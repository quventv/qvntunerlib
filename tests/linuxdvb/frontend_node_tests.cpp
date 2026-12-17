#include <cstddef>
#include <string>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "../support/present.hpp"
#include "adapters/linuxdvb/frontend_node.hpp"

using qvn::adapters::linuxdvb::FrontendNode;

TEST_CASE("A frontend node is read from its device name", "[linuxdvb][node]")
{
    /// @brief A device name and the numbers it names.
    struct Case {
        /// @brief The name.
        std::string name;
        /// @brief The adapter.
        std::size_t adapter;
        /// @brief The frontend.
        std::size_t frontend;
    };
    const auto each = GENERATE(Case{"/dev/dvb/adapter0/frontend0", 0, 0}, Case{"/dev/dvb/adapter12/frontend3", 12, 3},
        Case{"/dev/dvb/adapter999/frontend999", 999, 999}, Case{"/dev/dvb/adapter007/frontend01", 7, 1});
    INFO(each.name);
    const auto node = FrontendNode::parse(each.name);
    CHECK(qvn::testing::present(node).adapter == each.adapter);
    CHECK(qvn::testing::present(node).frontend == each.frontend);
}

TEST_CASE("Any other text is not a frontend node", "[linuxdvb][node]")
{
    const auto name = GENERATE(as<std::string>{}, "", "/dev/dvb/adapter/frontend0", "/dev/dvb/adapter0/frontend", "/dev/dvb/adapter0",
        "/dev/dvb/adapter1000/frontend0", "/dev/dvb/adapter0/frontend1000", "/dev/dvb/adapter0/frontend0/", "/dev/dvb/adapter0/frontend0x",
        "/dev/dvb/adapter0/frontend0 ", " /dev/dvb/adapter0/frontend0", "../dev/dvb/adapter0/frontend0", "/dev/dvb/adapter-1/frontend0",
        "/dev/dvb/adapter+1/frontend0", "/dev/dvb/Adapter0/frontend0", "/dev/dvb/adapter0/Frontend0", "/dev/dvb/adapter0/demux0",
        "/dev/dvb/adapter0/frontend0\n", "adapter0/frontend0", "/dev/dvb/adapter0frontend0", "/dev/dvb/adapter\xD9\xA0/frontend0",
        "/dev/dvb/adapter0//frontend0", "/dev/dvb/adapter0/frontend0/../../etc/passwd");
    INFO(name);
    CHECK_FALSE(FrontendNode::parse(name));
    CHECK_FALSE(FrontendNode::parse(std::string("/dev/dvb/adapter0/frontend0\0", 28)));
}
