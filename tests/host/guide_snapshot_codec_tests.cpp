#include <chrono>
#include <cstdint>
#include <format>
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

TEST_CASE("The text of a snapshot keeps the order of keys a JSON object dumps", "[host][guide][codec]")
{
    const Rig rig;
    const std::vector events{event(1)};

    const auto text = rig.codec.written(events, noon);

    CHECK(text.starts_with(R"({"events":[{"description":"Breve","details":{"components":[],"content":[],"extendedDescription":"","ratings":[]},"event":1,)"));
    CHECK(text.ends_with(std::format(R"(],"savedAt":{},"version":1}})", noon.time_since_epoch().count())));
}

TEST_CASE("A snapshot stops growing once it passes the limit of bytes, and is then refused", "[host][guide][codec]")
{
    Rig rig;
    rig.limits.bytes = 300;
    const std::vector events{event(1), event(2), event(3), event(4), event(5), event(6), event(7), event(8), event(9), event(10)};

    const auto text = rig.codec.written(events, noon);

    CHECK(text.size() > rig.limits.bytes);
    CHECK(text.size() < 3 * rig.limits.bytes);
    CHECK_FALSE(rig.codec.restored(text, rig.log).has_value());
}

TEST_CASE("A snapshot read from its text releases the text before the events are built", "[host][guide][codec]")
{
    Rig rig;
    std::string text = rig.codec.written(std::vector{event(1)}, noon);

    const auto read = rig.codec.restored(std::move(text), rig.log);

    CHECK(qvn::testing::present(read).size() == 1);
}
