#include <atomic>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstdint>
#include <ctime>
#include <optional>
#include <thread>

#include "application/silent_diagnostics.hpp"
#include "application/teletext/page_lookup.hpp"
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

struct Rig {
    Rig() = default;
    Rig(const Rig&) = delete;
    Rig& operator=(const Rig&) = delete;

    application::SilentDiagnostics diagnostics;
    TeletextPageCache cache{diagnostics};
    TeletextPageLookup lookup;
};

constexpr TeletextPageKey key_of(std::uint16_t subcode) { return {8, 0x88, subcode}; }

/// @brief Reads the processor time of this process, where the C library gives it: on Windows `clock` reads the wall.
/// @return The time, or nothing where it cannot be read.
std::optional<std::chrono::milliseconds> processor_time()
{
#if defined(_WIN32)
    return std::nullopt;
#else
    return std::chrono::milliseconds(1000 * std::clock() / CLOCKS_PER_SEC);
#endif
}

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

TEST_CASE("A lookup of a page that is not there gives up when the wait is spent, and finds it once it is stored", "[teletext][lookup]")
{
    Rig rig;

    CHECK_FALSE(rig.lookup.find(rig.cache, key_of(0), TeletextPageMatch::exact, 20ms, 5ms).has_value());
    CHECK_FALSE(rig.lookup.find(rig.cache, key_of(0), TeletextPageMatch::latest, 1ms, 1s).has_value());

    rig.cache.page(sub_page(0));
    CHECK(rig.lookup.find(rig.cache, key_of(0), TeletextPageMatch::exact, 20ms, 5ms).has_value());
}

TEST_CASE("A lookup with no patience waits for the time it was given and does not spin, and a page stored in that time ends it", "[teletext][lookup]")
{
    Rig rig;
    constexpr auto wait = 200ms;

    const auto cpu_before = processor_time();
    const auto begun = std::chrono::steady_clock::now();
    const auto none = rig.lookup.find(rig.cache, key_of(0), TeletextPageMatch::exact, wait, 0ms);
    const auto waited = std::chrono::steady_clock::now() - begun;
    const auto cpu_after = processor_time();

    CHECK_FALSE(none.has_value());
    CHECK(waited >= wait);
    // A spinning loop would use most of the wait.
    if (cpu_before && cpu_after) { CHECK(*cpu_after - *cpu_before < wait / 2); }

    std::optional<TeletextPage> found;
    std::atomic<bool> done{false};
    {
        std::jthread asker([&] {
            found = rig.lookup.find(rig.cache, key_of(0), TeletextPageMatch::exact, TeletextPageLookup::longest_wait, -1ms);
            done = true;
        });
        while (!done.load()) {
            rig.cache.page(sub_page(0));
            std::this_thread::yield();
        }
    }
    CHECK(found.has_value());
}

TEST_CASE("A cache that closes ends the wait of a lookup at once, with or without the page", "[teletext][lookup]")
{
    Rig rig;
    rig.cache.close();

    const auto begun = std::chrono::steady_clock::now();
    CHECK_FALSE(rig.lookup.find(rig.cache, key_of(0), TeletextPageMatch::exact, TeletextPageLookup::longest_wait, TeletextPageLookup::longest_wait).has_value());
    CHECK(std::chrono::steady_clock::now() - begun < 5s);
}

TEST_CASE("A wait of a lookup is ended by the closing of the cache that happens during it", "[teletext][lookup]")
{
    Rig rig;
    std::optional<TeletextPage> found;
    std::chrono::steady_clock::duration took{};
    {
        std::jthread asker([&] {
            const auto begun = std::chrono::steady_clock::now();
            found = rig.lookup.find(rig.cache, key_of(0), TeletextPageMatch::exact, TeletextPageLookup::longest_wait, TeletextPageLookup::longest_wait);
            took = std::chrono::steady_clock::now() - begun;
        });
        rig.cache.close();
    }

    CHECK_FALSE(found.has_value());
    CHECK(took < 5s);
}