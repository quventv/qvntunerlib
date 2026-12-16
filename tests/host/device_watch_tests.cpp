#include <chrono>
#include <expected>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "../support/manual_steady_clock.hpp"
#include "host/device_watch.hpp"

using namespace qvn;
using namespace std::chrono_literals;

namespace {

/// @brief Counts the listings asked for, and refuses each one.
class CountingViews final : public application::DeviceViews {
public:
    std::expected<std::vector<application::DeviceView>, application::TunerError> list() const override
    {
        ++listings;
        return std::unexpected(application::TunerError::failed);
    }
    std::expected<application::LocatedDevice, application::LocateRefusal> locate(std::size_t) const override
    {
        return std::unexpected(application::LocateRefusal{application::LocateRefusal::Kind::inventory_failed, application::TunerError::failed});
    }

    mutable int listings = 0;
};

} // namespace

TEST_CASE("The devices are listed at the first poll and then once a period, a refusal included", "[host][devices]")
{
    const CountingViews views;
    testing::ManualSteadyClock clock;
    host::DeviceWatch watch(views, clock, 30s);

    watch.poll();
    CHECK(views.listings == 1);

    clock.advance(29999ms);
    watch.poll();
    CHECK(views.listings == 1);

    clock.advance(1ms);
    watch.poll();
    watch.poll();
    CHECK(views.listings == 2);

    clock.advance(95s);
    watch.poll();
    watch.poll();
    CHECK(views.listings == 3);
}
