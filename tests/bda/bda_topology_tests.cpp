#include <optional>
#include <set>
#include <string_view>
#include <thread>
#include <utility>

#include <windows.h>

#include <catch2/catch_test_macros.hpp>

#include "adapters/bda/bda_topology.hpp"

using namespace qvn::adapters;

TEST_CASE("Every step of a topology reading has a name of its own", "[bda][topology]")
{
    std::set<std::string_view> names;
    for (const auto step : {BdaTopologyStep::initialize_com, BdaTopologyStep::display_name, BdaTopologyStep::bind_context, BdaTopologyStep::parse_name, BdaTopologyStep::bind_filter,
             BdaTopologyStep::topology_interface, BdaTopologyStep::node_types}) {
        CHECK(names.insert(code_of(step)).second);
    }
    CHECK(names.size() == 7);
}

namespace {

/// @brief Reads an absent device on a new thread.
/// @param first Apartment the thread joins first, or none.
/// @return The failed step and the result of joining an apartment afterwards.
std::pair<BdaTopologyStep, HRESULT> read_on_new_thread(std::optional<DWORD> first)
{
    std::pair<BdaTopologyStep, HRESULT> answer{BdaTopologyStep::initialize_com, E_FAIL};
    std::thread([&] {
        if (first.has_value()) { CoInitializeEx(nullptr, *first); }
        const auto read = BdaTopologyReader().read(R"(\\?\usb#vid_0000&pid_0000#absent#{71985f48-1ca1-11d3-9cc8-00c04f7971e0})");
        if (!read.has_value()) { answer.first = read.error().step; }
        // S_FALSE: the apartment is still held; S_OK: none.
        answer.second = CoInitializeEx(nullptr, first.value_or(COINIT_MULTITHREADED));
        if (SUCCEEDED(answer.second)) { CoUninitialize(); }
        if (first.has_value()) { CoUninitialize(); }
    }).join();
    return answer;
}

} // namespace

TEST_CASE("A thread with no apartment can read a topology and is left with none", "[bda][topology]")
{
    const auto [step, joined] = read_on_new_thread(std::nullopt);

    CHECK(step != BdaTopologyStep::initialize_com);
    CHECK(joined == S_OK);
}

TEST_CASE("A thread in a single-threaded apartment keeps it for the reading", "[bda][topology]")
{
    const auto [step, joined] = read_on_new_thread(COINIT_APARTMENTTHREADED);

    CHECK(step != BdaTopologyStep::initialize_com);
    CHECK(joined == S_FALSE);
}

TEST_CASE("An empty device path fails at the first step with the invalid argument result", "[bda][topology]")
{
    const auto read = BdaTopologyReader().read("");

    REQUIRE_FALSE(read.has_value());
    CHECK(read.error().step == BdaTopologyStep::display_name);
    CHECK(read.error().result != 0);
}
