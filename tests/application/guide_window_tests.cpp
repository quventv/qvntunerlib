#include <chrono>
#include <cstdint>
#include <limits>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "application/guide_window.hpp"

using namespace std::chrono_literals;
using qvn::application::GuideWindow;
using qvn::application::GuideWindowError;

namespace {

/// @brief The count of seconds of an instant.
using Rep = std::chrono::seconds::rep;

/// @brief The lowest count of seconds.
constexpr Rep lowest = (std::numeric_limits<Rep>::min)();
/// @brief The highest count of seconds.
constexpr Rep highest = (std::numeric_limits<Rep>::max)();
/// @brief The longest window, in seconds.
constexpr Rep longest = GuideWindow::longest.count();

/// @brief Makes an instant.
/// @param seconds The seconds since the epoch.
/// @return The instant.
constexpr std::chrono::sys_seconds instant(Rep seconds) { return std::chrono::sys_seconds(std::chrono::seconds(seconds)); }

/// @brief A pair of instants and what the window made of them is.
struct Pair {
    /// @brief The start.
    Rep from;
    /// @brief The end.
    Rep to;
    /// @brief Whether the window is accepted.
    bool accepted;
    /// @brief The refusal, when it is not accepted.
    GuideWindowError refusal;
};

/// @brief Pairs where a signed difference would wrap.
constexpr Pair pairs[] = {
    {lowest, highest, false, GuideWindowError::too_long},
    {lowest + 1, highest, false, GuideWindowError::too_long},
    {lowest, highest - 1, false, GuideWindowError::too_long},
    {lowest, 0, false, GuideWindowError::too_long},
    {lowest, lowest + 1, true, GuideWindowError::reversed},
    {lowest, lowest + longest, true, GuideWindowError::reversed},
    {lowest, lowest + longest + 1, false, GuideWindowError::too_long},
    {-1, highest, false, GuideWindowError::too_long},
    {0, highest, false, GuideWindowError::too_long},
    {1, highest, false, GuideWindowError::too_long},
    {highest - longest, highest, true, GuideWindowError::reversed},
    {highest - longest - 1, highest, false, GuideWindowError::too_long},
    {highest - 1, highest, true, GuideWindowError::reversed},
    {-longest / 2, longest / 2, true, GuideWindowError::reversed},
    {-longest / 2 - 1, longest / 2 + 1, false, GuideWindowError::too_long},
    {highest, lowest, false, GuideWindowError::reversed},
    {highest, highest, false, GuideWindowError::reversed},
    {lowest, lowest, false, GuideWindowError::reversed},
    {highest, highest - 1, false, GuideWindowError::reversed},
    {0, lowest, false, GuideWindowError::reversed},
};

static_assert(GuideWindow::make(instant(lowest), instant(highest)).error() == GuideWindowError::too_long);
static_assert(GuideWindow::make(instant(highest - 1), instant(highest)).has_value());

} // namespace

TEST_CASE("A pair of instants at the ends of the type is refused or accepted without a signed overflow", "[application][guide][window]")
{
    for (const auto& pair : pairs) {
        INFO("from " << pair.from << " to " << pair.to);
        const auto window = GuideWindow::make(instant(pair.from), instant(pair.to));
        REQUIRE(window.has_value() == pair.accepted);
        if (pair.accepted) {
            CHECK(window->from() == instant(pair.from));
            CHECK(window->to() == instant(pair.to));
        } else {
            CHECK(window.error() == pair.refusal);
        }
    }
}

TEST_CASE("The longest window is accepted and one second more is refused, wherever the window lies", "[application][guide][window]")
{
    for (const Rep start : {lowest, lowest + 1, Rep{-1'000'000'000}, Rep{-1}, Rep{0}, Rep{1'700'000'000}, highest - longest - 1}) {
        INFO("from " << start);
        CHECK(GuideWindow::make(instant(start), instant(start + longest)).has_value());
        if (start + longest < highest) { CHECK(GuideWindow::make(instant(start), instant(start + longest + 1)).error() == GuideWindowError::too_long); }
    }
}

TEST_CASE("An empty or reversed window is reversed whatever the distance between its instants", "[application][guide][window]")
{
    const std::vector<Rep> instants{lowest, lowest + 1, -1, 0, 1, highest - 1, highest};
    for (const Rep from : instants) {
        for (const Rep to : instants) {
            if (to > from) { continue; }
            INFO("from " << from << " to " << to);
            CHECK(GuideWindow::make(instant(from), instant(to)).error() == GuideWindowError::reversed);
        }
    }
}
