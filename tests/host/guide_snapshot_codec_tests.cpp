#include <chrono>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <spdlog/logger.h>

#include "../support/present.hpp"
#include "host/guide_snapshot_codec.hpp"

using namespace qvn;
using namespace std::chrono_literals;

namespace {

constexpr std::chrono::sys_seconds noon = std::chrono::sys_days(std::chrono::year(2026) / 12 / 7) + 12h;

application::GuideEvent event(std::uint16_t id)
{
    return application::GuideEvent{8572, 203, domain::ServiceId(1551), id, noon, 30min, "Titolo", "Breve"};
}

/// @brief Holds a codec over the limits of the host and the log it writes causes to.
struct Rig {
    host::GuideSnapshotLimits limits;
    host::GuideSnapshotCodec codec{limits};
    host::SnapshotLog log{std::make_shared<spdlog::logger>("codec"), "Guide"};
};

} // namespace

TEST_CASE("The text a codec writes is read back as the events it was made of", "[host][guide][codec]")
{
    Rig rig;
    const std::vector events{event(1), event(2)};

    const auto text = rig.codec.written(events, noon);
    const auto read = rig.codec.restored(text, rig.log);

    const auto& restored = qvn::testing::present(read);
    REQUIRE(restored.size() == 2);
    CHECK(restored[0].title == "Titolo");
    CHECK(restored[1].event == 2);
}

TEST_CASE("Text that is not a snapshot is refused whole, whatever it holds", "[host][guide][codec]")
{
    Rig rig;

    CHECK_FALSE(rig.codec.restored("", rig.log).has_value());
    CHECK_FALSE(rig.codec.restored("not json", rig.log).has_value());
    CHECK_FALSE(rig.codec.restored(R"({"version":2,"savedAt":0,"events":[]})", rig.log).has_value());
    CHECK_FALSE(rig.codec.restored(R"({"version":1,"savedAt":0,"events":[{"title":"x"}]})", rig.log).has_value());
}

TEST_CASE("A codec writes no more events than its limits allow", "[host][guide][codec]")
{
    Rig rig;
    rig.limits.events = 1;
    const std::vector events{event(1), event(2)};

    CHECK_THROWS_AS(rig.codec.written(events, noon), std::invalid_argument);
}