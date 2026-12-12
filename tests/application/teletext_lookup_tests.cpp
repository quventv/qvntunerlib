#include <atomic>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstdint>
#include <optional>
#include <stop_token>
#include <thread>
#include <utility>

#include "application/silent_diagnostics.hpp"
#include "application/teletext/page_lookup.hpp"
#include "eventually.hpp"
#include "manual_steady_clock.hpp"
#include "teletext_page_builder.hpp"

using namespace qvn;
using namespace qvn::application::teletext;
using namespace std::chrono_literals;

namespace {

/// @brief Makes a page of the magazine 8 and the number 0x88 with a sub-code.
TeletextPage sub_page(std::uint16_t subcode)
{
    auto header = testing::TeletextPageBuilder{}.plain_header(8, 0x88);
    header.subcode = subcode;
    return TeletextPage(header, std::nullopt);
}

/// @brief A clock a case moves by hand that counts how often it was read.
/// @details Composition, not inheritance of the manual clock: the counting is the only thing it adds, and the manual clock is `final`.
class CountingClock final : public application::SteadyClock {
public:
    /// @inheritdoc
    [[nodiscard]] time_point now() const noexcept override
    {
        ++reads_;
        return inner_.now();
    }

    /// @inheritdoc
    void pause(time_point seen, std::chrono::milliseconds step, std::stop_token stop) const override { inner_.pause(seen, step, std::move(stop)); }

    /// @brief Moves the clock on.
    /// @param by How far.
    void advance(std::chrono::milliseconds by) { inner_.advance(by); }

    /// @brief Counts the readings made so far.
    [[nodiscard]] unsigned reads() const noexcept { return reads_.load(); }

private:
    testing::ManualSteadyClock inner_;
    mutable std::atomic<unsigned> reads_{0};
};

struct Rig {
    Rig() = default;
    Rig(const Rig&) = delete;
    Rig& operator=(const Rig&) = delete;

    application::SilentDiagnostics diagnostics;
    TeletextPageCache cache{diagnostics};
    CountingClock clock;
    TeletextPageLookup lookup{clock};
};

constexpr TeletextPageKey key_of(std::uint16_t subcode) { return {8, 0x88, subcode}; }

} // namespace

TEST_CASE("A lookup that does not wait finds a page by its sub-code, or the latest of its number whatever the sub-code asked", "[teletext][lookup]")
{
    Rig rig;
    rig.cache.page(sub_page(5));
    rig.cache.page(sub_page(2));

    const auto exact = rig.lookup.find(rig.cache, key_of(5), TeletextPageMatch::exact, 0ms, 1s);
    REQUIRE(exact.has_value());
    CHECK(exact->header().subcode == 5);
    CHECK_FALSE(rig.lookup.find(rig.cache, key_of(3), TeletextPageMatch::exact, 0ms, 1s).has_value());

    const auto latest = rig.lookup.find(rig.cache, key_of(3), TeletextPageMatch::latest, 0ms, 1s);
    REQUIRE(latest.has_value());
    CHECK(latest->header().subcode == 2);
    CHECK_FALSE(rig.lookup.find(rig.cache, TeletextPageKey{8, 0x89, 0}, TeletextPageMatch::latest, 0ms, 1s).has_value());
    CHECK_FALSE(rig.lookup.find(rig.cache, TeletextPageKey{7, 0x88, 0}, TeletextPageMatch::latest, 0ms, 1s).has_value());
}

TEST_CASE("A lookup of a page that is not there gives up when the clock has run the wait out, and not before", "[teletext][lookup]")
{
    Rig rig;
    std::optional<TeletextPage> found;
    std::atomic<bool> done{false};
    {
        std::jthread asker([&] {
            found = rig.lookup.find(rig.cache, key_of(0), TeletextPageMatch::exact, 10s, 1ms);
            done = true;
        });
        REQUIRE(qvn::testing::eventually([&] { return rig.clock.reads() >= 2; }));
        // Nine seconds is not ten, so it still asks.
        rig.clock.advance(9s);
        const auto after = rig.clock.reads();
        REQUIRE(qvn::testing::eventually([&] { return rig.clock.reads() >= after + 2; }));
        CHECK_FALSE(done.load());
        while (!done.load()) {
            rig.clock.advance(1s);
            std::this_thread::yield();
        }
    }
    CHECK_FALSE(found.has_value());
}

TEST_CASE("A page stored while a lookup waits ends the wait with that page", "[teletext][lookup]")
{
    Rig rig;
    std::optional<TeletextPage> found;
    std::atomic<bool> done{false};
    {
        std::jthread asker([&] {
            found = rig.lookup.find(rig.cache, key_of(0), TeletextPageMatch::exact, 10s, 1ms);
            done = true;
        });
        while (!done.load()) {
            rig.cache.page(sub_page(0));
            std::this_thread::yield();
        }
    }
    CHECK(found.has_value());
}

TEST_CASE("A lookup with no patience waits for a change and does not read the clock again while nothing changes", "[teletext][lookup]")
{
    Rig rig;
    auto& clock = rig.clock;
    auto& cache = rig.cache;
    const auto& lookup = rig.lookup;
    std::optional<TeletextPage> found;
    std::atomic<bool> done{false};
    {
        std::jthread asker([&] {
            found = lookup.find(cache, key_of(0), TeletextPageMatch::exact, 10s, 0ms);
            done = true;
        });
        // A loop that never waits keeps reading.
        REQUIRE(qvn::testing::eventually([&] { return clock.reads() >= 2; }));
        const auto settled = clock.reads();
        for (int turn = 0; turn < 2000; ++turn) { std::this_thread::yield(); }
        CHECK(clock.reads() == settled);
        CHECK_FALSE(done.load());
        while (!done.load()) {
            cache.page(sub_page(0));
            std::this_thread::yield();
        }
    }
    CHECK(found.has_value());
}

TEST_CASE("A cache that closes ends the wait of a lookup at once, whether it closed before or during it", "[teletext][lookup]")
{
    Rig rig;
    rig.cache.close();
    CHECK_FALSE(rig.lookup.find(rig.cache, key_of(0), TeletextPageMatch::exact, TeletextPageLookup::longest_wait, TeletextPageLookup::longest_wait).has_value());

    Rig during;
    std::optional<TeletextPage> found = sub_page(1);
    std::atomic<bool> done{false};
    {
        std::jthread asker([&] {
            found = during.lookup.find(during.cache, key_of(0), TeletextPageMatch::exact, TeletextPageLookup::longest_wait, TeletextPageLookup::longest_wait);
            done = true;
        });
        during.cache.close();
        REQUIRE(qvn::testing::eventually([&] { return done.load(); }));
    }
    CHECK_FALSE(found.has_value());
}