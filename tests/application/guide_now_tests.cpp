#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "../support/present.hpp"
#include "application/guide_now.hpp"

using namespace qvn::application;
using namespace std::chrono_literals;
using qvn::domain::ServiceId;

namespace {

/// @brief The instant the cases ask at.
constexpr std::chrono::sys_seconds noon = std::chrono::sys_days(std::chrono::year(2026) / 12 / 7) + 12h;

/// @brief Makes an event.
/// @param service The service identifier.
/// @param id The event identifier.
/// @param starts The start.
/// @param lasts The length.
/// @param title The title.
/// @return The event.
GuideEvent event(std::uint16_t service, std::uint16_t id, std::chrono::sys_seconds starts, std::chrono::seconds lasts, std::string title)
{
    return GuideEvent{8572, 203, ServiceId(service), id, starts, lasts, std::move(title), ""};
}

/// @brief Makes a numbered service.
/// @param service The service identifier.
/// @param number The channel number.
/// @param network The original network.
/// @return The service.
NumberedService channel(std::uint16_t service, std::uint32_t number, std::uint16_t network = 8572)
{
    return NumberedService{ScannedService{network, 203, ServiceId(service), std::nullopt, "name"}, number};
}

} // namespace

TEST_CASE("A channel shows the event on the air and the one that starts next", "[application][guide][now]")
{
    const std::vector lineup{channel(1, 1)};
    const std::vector events{event(1, 1, noon - 1h, 90min, "On"), event(1, 2, noon + 30min, 1h, "Next"), event(1, 3, noon + 90min, 1h, "Later")};

    const auto answers = GuideNowReader().read(lineup, events, noon);

    REQUIRE(answers.size() == 1);
    REQUIRE(answers[0].now);
    CHECK(qvn::testing::present(answers[0].now).title == "On");
    REQUIRE(answers[0].next);
    CHECK(qvn::testing::present(answers[0].next).title == "Next");
}

TEST_CASE("An event is on the air from its first second to the one before its end", "[application][guide][now]")
{
    const std::vector lineup{channel(1, 1)};
    const std::vector events{event(1, 1, noon, 1h, "First"), event(1, 2, noon + 1h, 1h, "Second")};

    const auto at_start = GuideNowReader().read(lineup, events, noon);
    const auto at_end = GuideNowReader().read(lineup, events, noon + 1h);
    const auto before = GuideNowReader().read(lineup, events, noon - 1s);
    const auto after = GuideNowReader().read(lineup, events, noon + 2h);

    CHECK(qvn::testing::present(at_start[0].now).title == "First");
    CHECK(qvn::testing::present(at_start[0].next).title == "Second");
    CHECK(qvn::testing::present(at_end[0].now).title == "Second");
    CHECK_FALSE(at_end[0].next.has_value());
    CHECK_FALSE(before[0].now.has_value());
    CHECK(qvn::testing::present(before[0].next).title == "First");
    CHECK_FALSE(after[0].now.has_value());
    CHECK_FALSE(after[0].next.has_value());
}

TEST_CASE("Of events that overlap the one that started last is on the air", "[application][guide][now]")
{
    const std::vector lineup{channel(1, 1)};
    const std::vector events{event(1, 1, noon - 2h, 4h, "Long"), event(1, 2, noon - 10min, 1h, "Recent"), event(1, 3, noon - 1h, 3h, "Middle")};

    const auto answers = GuideNowReader().read(lineup, events, noon);

    CHECK(qvn::testing::present(answers[0].now).title == "Recent");
}

TEST_CASE("Each channel has its own events, and one without any answers with none", "[application][guide][now]")
{
    const std::vector lineup{channel(1, 1), channel(2, 2), channel(3, 3), channel(1, 4, 9999)};
    const std::vector events{event(1, 1, noon - 1h, 2h, "One"), event(2, 1, noon - 1h, 2h, "Two")};

    const auto answers = GuideNowReader().read(lineup, events, noon);

    REQUIRE(answers.size() == 4);
    CHECK(answers[0].channel.number == 1);
    CHECK(qvn::testing::present(answers[0].now).title == "One");
    CHECK(qvn::testing::present(answers[1].now).title == "Two");
    CHECK_FALSE(answers[2].now.has_value());
    CHECK_FALSE(answers[2].next.has_value());
    CHECK_FALSE(answers[3].now.has_value());
}

TEST_CASE("An event of no length and an event of a service outside the line-up are not read", "[application][guide][now]")
{
    const std::vector lineup{channel(1, 1)};
    const std::vector events{event(1, 1, noon - 1h, 0s, "Empty"), event(1, 2, noon + 1h, -5s, "Backwards"), event(9, 3, noon - 1h, 2h, "Elsewhere")};

    const auto answers = GuideNowReader().read(lineup, events, noon);

    CHECK_FALSE(answers[0].now.has_value());
    CHECK_FALSE(answers[0].next.has_value());
}

TEST_CASE("No channel is no answer, and the answers keep the order of the line-up", "[application][guide][now]")
{
    CHECK(GuideNowReader().read({}, {}, noon).empty());
    const std::vector lineup{channel(2, 20), channel(1, 10)};

    const auto answers = GuideNowReader().read(lineup, {}, noon);

    REQUIRE(answers.size() == 2);
    CHECK(answers[0].channel.number == 20);
    CHECK(answers[1].channel.number == 10);
}

TEST_CASE("An event of the same service number on another network or stream is not the service's", "[application][guide][now]")
{
    const std::vector lineup{channel(1, 1)};
    const GuideEvent other_network{1, 203, ServiceId(1), 1, noon - 1h, 2h, "Other network", ""};
    const GuideEvent other_stream{8572, 204, ServiceId(1), 2, noon - 1h, 2h, "Other stream", ""};
    const std::vector events{other_network, other_stream, event(1, 3, noon - 1h, 2h, "Own")};

    const auto answers = GuideNowReader().read(lineup, events, noon);

    REQUIRE(answers[0].now);
    CHECK(qvn::testing::present(answers[0].now).title == "Own");
    CHECK_FALSE(answers[0].next);
}

TEST_CASE("A service listed under two numbers answers under both with the same events", "[application][guide][now]")
{
    const std::vector lineup{channel(1, 1), channel(1, 2)};
    const std::vector events{event(1, 1, noon - 1h, 2h, "On")};

    const auto answers = GuideNowReader().read(lineup, events, noon);

    REQUIRE(answers.size() == 2);
    REQUIRE(answers[0].now);
    REQUIRE(answers[1].now);
    CHECK(qvn::testing::present(answers[0].now).title == "On");
    CHECK(qvn::testing::present(answers[1].now).title == "On");
    CHECK(answers[0].channel.number == 1);
    CHECK(answers[1].channel.number == 2);
}

TEST_CASE("An event that ends at the instant is neither on the air nor next, and one that starts there is on the air", "[application][guide][now]")
{
    const std::vector lineup{channel(1, 1)};
    const std::vector ended{event(1, 1, noon - 1h, 1h, "Ended")};
    const std::vector starting{event(1, 2, noon, 1h, "Starting")};

    const auto after = GuideNowReader().read(lineup, ended, noon);
    const auto at = GuideNowReader().read(lineup, starting, noon);

    CHECK_FALSE(after[0].now);
    CHECK_FALSE(after[0].next);
    REQUIRE(at[0].now);
    CHECK(qvn::testing::present(at[0].now).title == "Starting");
    CHECK_FALSE(at[0].next);
}

TEST_CASE("Of many events after the instant the one that starts first is next, whatever the order they arrive in", "[application][guide][now]")
{
    const std::vector lineup{channel(1, 1)};
    const std::vector events{event(1, 1, noon + 3h, 1h, "Third"), event(1, 2, noon + 1h, 1h, "First"), event(1, 3, noon + 2h, 1h, "Second")};

    const auto answers = GuideNowReader().read(lineup, events, noon);

    CHECK_FALSE(answers[0].now);
    REQUIRE(answers[0].next);
    CHECK(qvn::testing::present(answers[0].next).title == "First");
}