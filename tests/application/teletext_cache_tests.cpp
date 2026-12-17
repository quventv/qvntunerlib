#include <algorithm>
#include <atomic>
#include <chrono>
#include <thread>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "../support/present.hpp"
#include "../support/recording_diagnostics.hpp"
#include "application/teletext/page_cache.hpp"
#include "teletext_page_builder.hpp"

using namespace qvn;
using namespace std::chrono_literals;
using namespace qvn::application::teletext;

namespace {

/// @brief Makes the pages.
const testing::TeletextPageBuilder build{};

/// @brief Makes a page.
/// @param magazine The magazine.
/// @param number The page number.
/// @param subcode The sub-code.
/// @param mark The character at row 1, column 0.
/// @return The page.
TeletextPage page_of(std::uint8_t magazine, std::uint8_t number, std::uint16_t subcode = 0, char32_t mark = U' ')
{
    auto header = build.plain_header(magazine, number);
    header.subcode = subcode;
    TeletextPage page(header);
    page.at(1, 0).character = mark;
    return page;
}

/// @brief Makes a key.
/// @param magazine The magazine.
/// @param number The page number.
/// @param subcode The sub-code.
/// @return The key.
TeletextPageKey key_of(std::uint8_t magazine, std::uint8_t number, std::uint16_t subcode = 0)
{
    return {magazine, number, subcode};
}

/// @brief Gets the key of the page stored at a count; the counts below 1023 are all different and none is the key the cases name apart.
/// @param count The count.
/// @return The key.
TeletextPageKey key_at(std::size_t count)
{
    return key_of(static_cast<std::uint8_t>(1 + count % 8), static_cast<std::uint8_t>(count / 8 % 128), 0);
}

/// @brief Stores the pages of the counts from `first` up to `last`, the lowest count the oldest.
/// @param cache The cache.
/// @param first The first count.
/// @param last The count after the last.
void store(TeletextPageCache& cache, std::size_t first, std::size_t last)
{
    for (std::size_t count = first; count < last; ++count) {
        const auto key = key_at(count);
        cache.page(page_of(key.magazine, key.page, key.subcode));
    }
}

/// @brief The magazine of the page a case keeps.
constexpr std::uint8_t kept_magazine = 8;
/// @brief The number of the page a case keeps.
constexpr std::uint8_t kept_page = 0x7F;

/// @brief Reads the character a cached page shows at row 1, column 0.
/// @param page The page, which must be there.
/// @return The character.
char32_t mark_of(const std::optional<TeletextPage>& page)
{
    return testing::present(page).at(1, 0).character;
}

} // namespace

TEST_CASE("A stored page is found by its number and by its key", "[teletext][cache]")
{
    testing::RecordingDiagnostics diagnostics;
    TeletextPageCache cache(diagnostics);

    cache.page(page_of(1, 0x10, 0, U'a'));

    CHECK(mark_of(cache.latest(1, 0x10)) == U'a');
    CHECK(mark_of(cache.find(key_of(1, 0x10, 0))) == U'a');
    CHECK_FALSE(cache.latest(1, 0x11).has_value());
    CHECK_FALSE(cache.latest(2, 0x10).has_value());
    CHECK_FALSE(cache.find(key_of(1, 0x10, 1)).has_value());
}

TEST_CASE("A page of the same key replaces the one stored", "[teletext][cache]")
{
    testing::RecordingDiagnostics diagnostics;
    TeletextPageCache cache(diagnostics);

    cache.page(page_of(1, 0x10, 0, U'a'));
    cache.page(page_of(1, 0x10, 0, U'b'));

    CHECK(cache.keys().size() == 1);
    CHECK(mark_of(cache.latest(1, 0x10)) == U'b');
}

TEST_CASE("The latest of a number is the sub-page stored last and every sub-page stays", "[teletext][cache]")
{
    testing::RecordingDiagnostics diagnostics;
    TeletextPageCache cache(diagnostics);

    cache.page(page_of(1, 0x10, 1, U'a'));
    cache.page(page_of(1, 0x10, 2, U'b'));
    cache.page(page_of(1, 0x10, 1, U'c'));

    CHECK(cache.keys().size() == 2);
    CHECK(mark_of(cache.latest(1, 0x10)) == U'c');
    CHECK(qvn::testing::present(cache.latest(1, 0x10)).header().subcode == 1);
    CHECK(mark_of(cache.find(key_of(1, 0x10, 2))) == U'b');
}

TEST_CASE("The keys come in order of magazine, number and sub-code", "[teletext][cache]")
{
    testing::RecordingDiagnostics diagnostics;
    TeletextPageCache cache(diagnostics);
    cache.page(page_of(2, 0x05));
    cache.page(page_of(1, 0x20, 3));
    cache.page(page_of(1, 0x20, 1));
    cache.page(page_of(1, 0x10));

    const auto keys = cache.keys();

    REQUIRE(keys.size() == 4);
    CHECK(keys[0] == key_of(1, 0x10, 0));
    CHECK(keys[1] == key_of(1, 0x20, 1));
    CHECK(keys[2] == key_of(1, 0x20, 3));
    CHECK(keys[3] == key_of(2, 0x05, 0));
}

TEST_CASE("Past its limit the cache drops the page stored longest ago", "[teletext][cache]")
{
    testing::RecordingDiagnostics diagnostics;
    TeletextPageCache cache(diagnostics);
    store(cache, 0, TeletextPageCache::max_pages);
    INFO("pages held after filling: " << cache.keys().size() << ", limit: " << TeletextPageCache::max_pages);
    REQUIRE(cache.keys().size() == TeletextPageCache::max_pages);

    store(cache, TeletextPageCache::max_pages, TeletextPageCache::max_pages + 1);

    INFO("pages held after one more: " << cache.keys().size());
    CHECK(cache.keys().size() == TeletextPageCache::max_pages);
    CHECK_FALSE(cache.find(key_at(0)).has_value());
    CHECK(cache.find(key_at(1)).has_value());
    CHECK(cache.find(key_at(TeletextPageCache::max_pages)).has_value());
}

TEST_CASE("A page stored again is not the oldest", "[teletext][cache]")
{
    testing::RecordingDiagnostics diagnostics;
    TeletextPageCache cache(diagnostics);
    store(cache, 0, TeletextPageCache::max_pages);
    cache.page(page_of(key_at(0).magazine, key_at(0).page, key_at(0).subcode, U'z'));

    store(cache, TeletextPageCache::max_pages, TeletextPageCache::max_pages + 1);

    CHECK(mark_of(cache.find(key_at(0))) == U'z');
    CHECK_FALSE(cache.find(key_at(1)).has_value());
}

TEST_CASE("Dropping a page leaves the latest of its number pointing at the sub-page that stays", "[teletext][cache]")
{
    testing::RecordingDiagnostics diagnostics;
    TeletextPageCache cache(diagnostics);
    cache.page(page_of(kept_magazine, kept_page, 0, U'a'));
    cache.page(page_of(kept_magazine, kept_page, 1, U'b'));
    store(cache, 0, TeletextPageCache::max_pages - 2);
    INFO("pages held after filling: " << cache.keys().size() << ", limit: " << TeletextPageCache::max_pages);
    REQUIRE(cache.keys().size() == TeletextPageCache::max_pages);

    store(cache, TeletextPageCache::max_pages - 2, TeletextPageCache::max_pages - 1);

    CHECK_FALSE(cache.find(key_of(kept_magazine, kept_page, 0)).has_value());
    CHECK(mark_of(cache.latest(kept_magazine, kept_page)) == U'b');
    CHECK(qvn::testing::present(cache.latest(kept_magazine, kept_page)).header().subcode == 1);
}

TEST_CASE("Dropping the only page of a number removes the number", "[teletext][cache]")
{
    testing::RecordingDiagnostics diagnostics;
    TeletextPageCache cache(diagnostics);
    cache.page(page_of(kept_magazine, kept_page));
    store(cache, 0, TeletextPageCache::max_pages - 1);
    REQUIRE(cache.keys().size() == TeletextPageCache::max_pages);

    store(cache, TeletextPageCache::max_pages - 1, TeletextPageCache::max_pages);

    CHECK_FALSE(cache.latest(kept_magazine, kept_page).has_value());
}

TEST_CASE("Each storing is a numbered change", "[teletext][cache]")
{
    testing::RecordingDiagnostics diagnostics;
    TeletextPageCache cache(diagnostics);
    CHECK(cache.sequence() == 0);
    CHECK(cache.changes_after(0).changes.empty());

    cache.page(page_of(1, 0x10));
    cache.page(page_of(1, 0x11));
    cache.page(page_of(1, 0x10));

    const auto all = cache.changes_after(0);
    REQUIRE(all.changes.size() == 3);
    CHECK(all.sequence == 3);
    CHECK_FALSE(all.missed);
    CHECK(all.changes[0].sequence == 1);
    CHECK(all.changes[0].key == key_of(1, 0x10));
    CHECK(all.changes[2].key == key_of(1, 0x10));
    const auto later = cache.changes_after(2);
    REQUIRE(later.changes.size() == 1);
    CHECK(later.changes[0].sequence == 3);
    CHECK(cache.changes_after(3).changes.empty());
    CHECK_FALSE(cache.changes_after(3).missed);
}

TEST_CASE("The record of changes keeps the latest ones and says when a reader missed some", "[teletext][cache]")
{
    testing::RecordingDiagnostics diagnostics;
    TeletextPageCache cache(diagnostics);
    for (unsigned count = 0; count < 300; ++count) { cache.page(page_of(static_cast<std::uint8_t>(1 + count % 8), static_cast<std::uint8_t>(count % 100))); }

    const auto from_start = cache.changes_after(0);
    CHECK(from_start.changes.size() == TeletextPageCache::max_changes);
    CHECK(from_start.missed);
    CHECK(from_start.sequence == 300);
    CHECK(from_start.changes.front().sequence == 45);
    CHECK(cache.changes_after(43).missed);
    CHECK_FALSE(cache.changes_after(44).missed);
    CHECK(cache.changes_after(44).changes.size() == TeletextPageCache::max_changes);
    CHECK_FALSE(cache.changes_after(300).missed);
}

TEST_CASE("A wait ends at once when a change is already there and times out when none comes", "[teletext][cache]")
{
    testing::RecordingDiagnostics diagnostics;
    TeletextPageCache cache(diagnostics);

    CHECK_FALSE(cache.wait_for_change(0, std::chrono::milliseconds(1)));
    cache.page(page_of(1, 0x10));
    CHECK(cache.wait_for_change(0, std::chrono::milliseconds(1)));
    CHECK_FALSE(cache.wait_for_change(1, std::chrono::milliseconds(1)));
}

TEST_CASE("A wait is woken by the next change", "[teletext][cache]")
{
    testing::RecordingDiagnostics diagnostics;
    TeletextPageCache cache(diagnostics);
    std::atomic<bool> woken{false};
    std::thread waiter([&] { woken = cache.wait_for_change(0, std::chrono::seconds(10)); });

    cache.page(page_of(1, 0x10));
    waiter.join();

    CHECK(woken.load());
}

TEST_CASE("Closing wakes the waiters and ends later waits at once, and a closed cache takes no page", "[teletext][cache]")
{
    testing::RecordingDiagnostics diagnostics;
    TeletextPageCache cache(diagnostics);
    std::atomic<bool> woken{true};
    std::thread waiter([&] { woken = cache.wait_for_change(0, std::chrono::seconds(10)); });
    cache.page(page_of(1, 0x10));
    waiter.join();
    woken = true;
    std::thread second([&] { woken = cache.wait_for_change(1, std::chrono::seconds(10)); });

    cache.close();
    second.join();

    CHECK_FALSE(woken.load());
    CHECK(cache.closed());
    cache.page(page_of(1, 0x11));
    CHECK(cache.sequence() == 1);
    CHECK_FALSE(cache.latest(1, 0x11).has_value());
    CHECK(mark_of(cache.latest(1, 0x10)) == U' ');
    CHECK_FALSE(cache.wait_for_change(1, std::chrono::seconds(10)));
}

TEST_CASE("A cache stored from one thread is read from others without a lost change", "[teletext][cache]")
{
    testing::RecordingDiagnostics diagnostics;
    TeletextPageCache cache(diagnostics);
    std::atomic<bool> stop{false};
    std::atomic<bool> gap{false};
    std::vector<std::thread> readers;
    readers.reserve(3);
    for (int reader = 0; reader < 3; ++reader) {
        readers.emplace_back([&] {
            std::uint64_t seen = 0;
            while (!stop.load()) {
                static_cast<void>(cache.wait_for_change(seen, 2ms));
                const auto changes = cache.changes_after(seen);
                for (const auto& change : changes.changes) {
                    if (!changes.missed && change.sequence != seen + 1) { gap = true; }
                    seen = change.sequence;
                }
                seen = std::max(seen, changes.sequence);
                static_cast<void>(cache.keys());
                static_cast<void>(cache.latest(1, 0x10));
            }
        });
    }

    for (unsigned count = 0; count < 400; ++count) { cache.page(page_of(static_cast<std::uint8_t>(1 + count % 8), static_cast<std::uint8_t>(count % 200), static_cast<std::uint16_t>(count % 3))); }
    stop = true;
    for (auto& reader : readers) { reader.join(); }

    CHECK(cache.sequence() == 400);
    CHECK_FALSE(gap.load());
    CHECK(cache.keys().size() <= TeletextPageCache::max_pages);
}

TEST_CASE("A page evicted from a full cache is written at Debug and a cache that is not full writes nothing", "[teletext][cache][diagnostics]")
{
    testing::RecordingDiagnostics diagnostics;
    TeletextPageCache cache(diagnostics);
    for (std::size_t count = 0; count < TeletextPageCache::max_pages; ++count) {
        cache.page(page_of(static_cast<std::uint8_t>(1 + count % 8), static_cast<std::uint8_t>(count / 8 % 200), static_cast<std::uint16_t>(count / 1600)));
    }
    CHECK(diagnostics.count(application::DiagnosticLevel::debug, "teletext.cache") == 0);

    cache.page(page_of(8, 0x99, 0x3F));

    CHECK(diagnostics.count(application::DiagnosticLevel::debug, "teletext.cache") == 1);
    CHECK(diagnostics.last_message("teletext.cache").find("was evicted") != std::string::npos);
    cache.close();
    cache.close();
    CHECK(diagnostics.count(application::DiagnosticLevel::debug, "teletext.cache") == 2);
}

TEST_CASE("A page of a magazine outside 1 to 8 or of a sub-code past the last is left out and warned of, and the edges are pages", "[teletext][cache][diagnostics]")
{
    testing::RecordingDiagnostics diagnostics;
    TeletextPageCache cache(diagnostics);

    for (const auto& [magazine, subcode] : {std::pair<std::uint8_t, std::uint16_t>{0, 0}, {9, 0}, {255, 0}, {1, 0x3F80}, {8, 0xFFFF}}) {
        cache.page(page_of(magazine, 0x10, subcode));
    }

    CHECK(cache.empty());
    CHECK(cache.sequence() == 0);
    CHECK(cache.changes_after(0).changes.empty());
    CHECK(diagnostics.count(application::DiagnosticLevel::warning, "teletext.cache_refused") == 5);

    cache.page(page_of(1, 0x10, 0));
    cache.page(page_of(8, 0xFE, TeletextPageKey::last_subcode));
    CHECK(cache.sequence() == 2);
    CHECK(cache.keys().size() == 2);
    CHECK(diagnostics.count(application::DiagnosticLevel::warning, "teletext.cache_refused") == 5);
}

TEST_CASE("Releasing a cache closes it and gives its pages back", "[teletext][cache]")
{
    testing::RecordingDiagnostics diagnostics;
    TeletextPageCache cache(diagnostics);
    cache.page(page_of(1, 0x80));
    cache.page(page_of(1, 0x81, 2));

    cache.release();

    CHECK(cache.closed());
    CHECK(cache.keys().empty());
    CHECK_FALSE(cache.latest(1, 0x80).has_value());
    CHECK_FALSE(cache.find(key_of(1, 0x81, 2)).has_value());
    cache.page(page_of(1, 0x82));
    CHECK(cache.keys().empty());
    CHECK(cache.sequence() == 2);
}

TEST_CASE("Releasing a cache wakes the readers that wait", "[teletext][cache]")
{
    testing::RecordingDiagnostics diagnostics;
    TeletextPageCache cache(diagnostics);
    std::atomic<bool> woken{true};
    std::thread waiter([&] { woken = cache.wait_for_change(0, std::chrono::seconds(10)); });

    cache.release();
    waiter.join();

    CHECK_FALSE(woken.load());
}

TEST_CASE("The cache holds a bounded number of bytes", "[teletext][cache]")
{
    CHECK(TeletextPageCache::max_pages * sizeof(TeletextPage) <= TeletextPageCache::max_bytes);
}

TEST_CASE("The latest changes keep the page they stored, even one a later change replaced", "[teletext][cache]")
{
    testing::RecordingDiagnostics diagnostics;
    TeletextPageCache cache(diagnostics);
    cache.page(page_of(1, 0x10, 0, U'a'));
    cache.page(page_of(1, 0x10, 0, U'b'));

    const auto changes = cache.changes_after(0).changes;

    REQUIRE(changes.size() == 2);
    REQUIRE(changes[0].page != nullptr);
    REQUIRE(changes[1].page != nullptr);
    CHECK(changes[0].page->at(1, 0).character == U'a');
    CHECK(changes[1].page->at(1, 0).character == U'b');
    CHECK(mark_of(cache.find(key_of(1, 0x10, 0))) == U'b');
}

TEST_CASE("Only the latest few changes keep their page, and a released cache keeps none", "[teletext][cache]")
{
    testing::RecordingDiagnostics diagnostics;
    TeletextPageCache cache(diagnostics);
    const std::size_t total = TeletextPageCache::retained_snapshots + 3;
    for (std::size_t count = 0; count < total; ++count) { cache.page(page_of(1, 0x10, static_cast<std::uint16_t>(count))); }

    const auto changes = cache.changes_after(0).changes;

    REQUIRE(changes.size() == total);
    for (std::size_t at = 0; at < total; ++at) {
        INFO("change " << at);
        CHECK((changes[at].page != nullptr) == (at >= total - TeletextPageCache::retained_snapshots));
    }
    cache.release();
    for (const auto& change : cache.changes_after(0).changes) { CHECK(change.page == nullptr); }
}

TEST_CASE("A cache says whether it holds a page without listing them", "[teletext][cache]")
{
    testing::RecordingDiagnostics diagnostics;
    TeletextPageCache cache(diagnostics);
    CHECK(cache.empty());

    cache.page(page_of(1, 0x10));
    CHECK_FALSE(cache.empty());

    cache.release();
    CHECK(cache.empty());
}
