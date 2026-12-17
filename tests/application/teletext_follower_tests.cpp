#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "application/silent_diagnostics.hpp"
#include "application/teletext/page_cache.hpp"
#include "application/teletext/subtitle_extractor.hpp"
#include "application/teletext/subtitle_follower.hpp"
#include "manual_steady_clock.hpp"
#include "teletext_page_builder.hpp"
#include "teletext_subtitle_pages.hpp"

using namespace qvn;
using namespace qvn::application::teletext;
using namespace std::chrono_literals;
using qvn::testing::subtitle_page;

namespace {

/// @brief Holds a cache, a clock a case moves and a follower of the page 888 over them.
struct Rig {
    /// @brief Makes a rig.
    /// @param limit The longest time the follower lets a cue show.
    explicit Rig(std::chrono::milliseconds limit = TeletextSubtitleExtractor::max_cue_time) : follower(cache, 8, 0x88, clock, limit) {}
    Rig(const Rig&) = delete;
    Rig& operator=(const Rig&) = delete;

    /// @brief Stores a page and hands the change it made to the follower.
    /// @param page The page.
    void store(const TeletextPage& page)
    {
        cache.page(page);
        follower.apply(cache.changes_after(seen));
        seen = cache.sequence();
    }

    /// @brief Takes the lines of the cache.
    application::SilentDiagnostics diagnostics;
    /// @brief The cache the pages are stored in.
    TeletextPageCache cache{diagnostics};
    /// @brief The clock the follower reads.
    qvn::testing::ManualSteadyClock clock;
    /// @brief The follower under test.
    TeletextSubtitleFollower follower;
    /// @brief The sequence of the last change the follower has been given.
    std::uint64_t seen = 0;
};

/// @brief The duration in ticks of a cue the limit ended.
constexpr std::uint64_t cap = TeletextSubtitleExtractor::max_cue_ticks;

} // namespace

TEST_CASE("A cue no page ended is given once the limit has passed on the clock of the follower, and not a millisecond before", "[teletext][subtitle][follower]")
{
    Rig rig;
    rig.store(subtitle_page(90'000, {{20, "Hello"}}));

    rig.clock.advance(TeletextSubtitleExtractor::max_cue_time - 1ms);
    rig.follower.idle();
    CHECK(rig.follower.take().empty());

    rig.clock.advance(1ms);
    rig.follower.idle();
    const auto cues = rig.follower.take();
    REQUIRE(cues.size() == 1);
    CHECK(cues[0].start_pts == 90'000);
    CHECK(cues[0].duration_ticks == cap);
    CHECK(cues[0].lines == std::vector<std::string>{"Hello"});

    // Nothing is armed now, so no time brings it back.
    rig.clock.advance(24h);
    rig.follower.idle();
    CHECK(rig.follower.take().empty());
}

TEST_CASE("The limit of a follower is its own, and a follower with nothing on show never ends anything", "[teletext][subtitle][follower]")
{
    Rig quick(500ms);
    quick.clock.advance(24h);
    quick.follower.idle();
    CHECK(quick.follower.take().empty());

    quick.store(subtitle_page(0, {{20, "Quick"}}));
    quick.clock.advance(499ms);
    quick.follower.idle();
    CHECK(quick.follower.take().empty());
    quick.clock.advance(1ms);
    quick.follower.idle();
    CHECK(quick.follower.take().size() == 1);
}

TEST_CASE("The limit runs from the moment a cue began to show, not from the cue before it", "[teletext][subtitle][follower]")
{
    Rig rig;
    rig.store(subtitle_page(90'000, {{20, "First"}}));
    rig.clock.advance(9s);
    rig.store(subtitle_page(180'000, {}));
    REQUIRE(rig.follower.take().size() == 1);

    rig.store(subtitle_page(270'000, {{20, "Second"}}));
    rig.clock.advance(9s + 999ms);
    rig.follower.idle();
    CHECK(rig.follower.take().empty());
    rig.clock.advance(1ms);
    rig.follower.idle();
    const auto cues = rig.follower.take();
    REQUIRE(cues.size() == 1);
    CHECK(cues[0].lines == std::vector<std::string>{"Second"});
}

TEST_CASE("A cue a page ended in time is not given again by the wait, and each cue is taken once", "[teletext][subtitle][follower]")
{
    Rig rig;
    rig.store(subtitle_page(90'000, {{20, "Hello"}}));
    rig.store(subtitle_page(270'000, {}));

    rig.clock.advance(1h);
    rig.follower.idle();
    const auto cues = rig.follower.take();
    REQUIRE(cues.size() == 1);
    CHECK(cues[0].duration_ticks == 180'000);
    CHECK(rig.follower.take().empty());
}

TEST_CASE("A change whose page the record let go is read from the cache, and the pages of other numbers are left alone", "[teletext][subtitle][follower]")
{
    Rig rig;
    const testing::TeletextPageBuilder build{};
    rig.cache.page(subtitle_page(90'000, {{20, "Hello"}}));
    rig.cache.page(subtitle_page(90'000, {{20, "Other magazine"}}, 7, 0x88));
    rig.cache.page(subtitle_page(90'000, {{20, "Other number"}}, 8, 0x89));
    // Only the latest changes keep their page.
    for (std::uint8_t number = 0; number <= TeletextPageCache::retained_snapshots; ++number) { rig.cache.page(TeletextPage(build.plain_header(1, number), std::nullopt)); }

    const auto changes = rig.cache.changes_after(0);
    REQUIRE_FALSE(changes.missed);
    REQUIRE(changes.changes.front().page == nullptr);
    rig.follower.apply(changes);
    rig.follower.close();

    const auto cues = rig.follower.take();
    REQUIRE(cues.size() == 1);
    CHECK(cues[0].lines == std::vector<std::string>{"Hello"});
}

TEST_CASE("A page of another number stored while a cue is on show leaves the cue as it was", "[teletext][subtitle][follower]")
{
    Rig rig;
    rig.store(subtitle_page(90'000, {{20, "Hello"}}));
    rig.store(subtitle_page(120'000, {{20, "Elsewhere"}}, 8, 0x89));
    rig.follower.close();

    const auto cues = rig.follower.take();
    REQUIRE(cues.size() == 1);
    CHECK(cues[0].lines == std::vector<std::string>{"Hello"});
}