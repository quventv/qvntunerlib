#include <cstdint>
#include <expected>
#include <limits>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "application/channel_grid.hpp"
#include "application/grid_band_plans.hpp"
#include "domain/multiplex.hpp"

using namespace qvn;
using application::BandPlanError;
using application::ChannelBlock;
using application::ChannelGrid;

namespace {

/// @brief The highest frequency a grid admits.
constexpr std::uint64_t highest = domain::Frequency::highest_hertz;
/// @brief The lowest frequency a grid admits.
constexpr std::uint64_t lowest = domain::Frequency::lowest_hertz;

/// @brief Makes a grid from blocks.
/// @param blocks The blocks.
/// @return The grid, or the refusal.
std::expected<ChannelGrid, BandPlanError> grid_of(std::vector<ChannelBlock> blocks)
{
    return ChannelGrid::make(blocks);
}

} // namespace

TEST_CASE("A grid accepts a block that touches every limit", "[band][grid]")
{
    const auto block = GENERATE(ChannelBlock{lowest, 1'700'000, 1}, ChannelBlock{highest, 10'000'000, 1},
        ChannelBlock{474'000'000, 1'700'000, 1}, ChannelBlock{474'000'000, 10'000'000, 1},
        ChannelBlock{474'000'000, 1'700'000, 1024}, ChannelBlock{highest - 10'000'000, 10'000'000, 2});
    const auto grid = grid_of({block});
    REQUIRE(grid);
    CHECK(grid->channels().size() == block.channels);
    CHECK(grid->channels().front().frequency.hertz() == block.first_hertz);
    CHECK(grid->channels().back().frequency.hertz() == block.first_hertz + std::uint64_t(block.channels - 1) * block.width_hertz);
}

TEST_CASE("A grid refuses a block one step past a limit", "[band][grid]")
{
    const auto block = GENERATE(ChannelBlock{474'000'000, 8'000'000, 0}, ChannelBlock{474'000'000, 1'700'000, 1025},
        ChannelBlock{474'000'000, 1'699'999, 1}, ChannelBlock{474'000'000, 10'000'001, 1}, ChannelBlock{474'000'000, 0, 1},
        ChannelBlock{lowest - 1, 8'000'000, 1}, ChannelBlock{highest + 1, 8'000'000, 1},
        ChannelBlock{highest - 5'000'000, 10'000'000, 2}, ChannelBlock{std::numeric_limits<std::uint64_t>::max(), 8'000'000, 2},
        ChannelBlock{0, 8'000'000, 1}, ChannelBlock{474'000'000, std::numeric_limits<std::uint32_t>::max(), 2},
        ChannelBlock{474'000'000, 8'000'000, std::numeric_limits<std::uint32_t>::max()});
    const auto grid = grid_of({block});
    REQUIRE_FALSE(grid);
    CHECK(grid.error() == BandPlanError::range);
}

TEST_CASE("A grid counts its channels across blocks and caps its blocks", "[band][grid]")
{
    CHECK(grid_of({}).error() == BandPlanError::range);
    CHECK(grid_of({{474'000'000, 8'000'000, 512}, {600'000'000, 8'000'000, 512}}));
    CHECK(grid_of({{474'000'000, 8'000'000, 512}, {600'000'000, 8'000'000, 513}}).error() == BandPlanError::range);
    CHECK(grid_of(std::vector<ChannelBlock>(ChannelGrid::max_blocks, {474'000'000, 8'000'000, 1})));
    CHECK(grid_of(std::vector<ChannelBlock>(ChannelGrid::max_blocks + 1, {474'000'000, 8'000'000, 1})).error() == BandPlanError::range);
}

TEST_CASE("A grid lists block after block, each channel one width above the last", "[band][grid]")
{
    const auto grid = grid_of({{177'500'000, 7'000'000, 2}, {474'000'000, 8'000'000, 2}});
    REQUIRE(grid);
    const auto channels = grid->channels();
    REQUIRE(channels.size() == 4);
    CHECK(channels[0].frequency.hertz() == 177'500'000);
    CHECK(channels[1].frequency.hertz() == 184'500'000);
    CHECK(channels[1].width_hertz == 7'000'000);
    CHECK(channels[2].frequency.hertz() == 474'000'000);
    CHECK(channels[3].frequency.hertz() == 482'000'000);
    CHECK(channels[3].width_hertz == 8'000'000);
}

TEST_CASE("The terrestrial leaf offers DVB-T and then DVB-T2 on each channel", "[band][grid]")
{
    const application::TerrestrialGridPlan plan(*grid_of({{474'000'000, 8'000'000, 3}}));
    const application::CarrierPlan& as_plan = plan;
    const auto groups = as_plan.groups();
    REQUIRE(groups.size() == 3);
    for (std::size_t at = 0; at < groups.size(); ++at) {
        const auto candidates = groups[at].candidates();
        REQUIRE(candidates.size() == 2);
        const auto& first = dynamic_cast<const domain::TerrestrialMultiplex&>(*candidates[0]);
        const auto& second = dynamic_cast<const domain::TerrestrialMultiplex&>(*candidates[1]);
        CHECK(first.frequency().hertz() == 474'000'000 + at * 8'000'000);
        CHECK(first.bandwidth_hertz() == 8'000'000);
        CHECK(first.generation() == domain::TerrestrialGeneration::first);
        CHECK(second.generation() == domain::TerrestrialGeneration::second);
        CHECK_FALSE(first.plp());
        CHECK_FALSE(second.plp());
    }
    CHECK(as_plan.carriers().size() == 6);
}

TEST_CASE("The cable leaf refuses a rate list that cannot fit a channel", "[band][grid][cable]")
{
    const auto eight = *grid_of({{474'000'000, 8'000'000, 1}});
    const auto mixed = *grid_of({{474'000'000, 8'000'000, 1}, {114'000'000, 6'000'000, 1}});
    CHECK(application::CableGridPlan::make(eight, {7'999'999}));
    CHECK(application::CableGridPlan::make(mixed, {5'999'999}));
    CHECK(application::CableGridPlan::make(eight, {}).error() == BandPlanError::range);
    CHECK(application::CableGridPlan::make(eight, {0}).error() == BandPlanError::range);
    CHECK(application::CableGridPlan::make(eight, {8'000'000}).error() == BandPlanError::range);
    CHECK(application::CableGridPlan::make(mixed, {7'000'000}).error() == BandPlanError::range);
    CHECK(application::CableGridPlan::make(eight, {6'900'000, 6'875'000, 6'900'000}).error() == BandPlanError::range);
    CHECK(application::CableGridPlan::make(eight, std::vector<std::uint32_t>(9, 1)).error() == BandPlanError::range);
    CHECK(application::CableGridPlan::make(eight, {1, 2, 3, 4, 5, 6, 7, 8}));
}

TEST_CASE("The ATSC leaf offers one carrier on each channel", "[band][grid]")
{
    const application::AtscGridPlan plan(*grid_of({{473'000'000, 6'000'000, 2}}));
    const auto groups = plan.groups();
    REQUIRE(groups.size() == 2);
    for (std::size_t at = 0; at < groups.size(); ++at) {
        REQUIRE(groups[at].candidates().size() == 1);
        const auto& carrier = dynamic_cast<const domain::AtscMultiplex&>(*groups[at].candidates().front());
        CHECK(carrier.frequency().hertz() == 473'000'000 + at * 6'000'000);
    }
}
