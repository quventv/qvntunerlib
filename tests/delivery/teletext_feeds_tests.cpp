#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <type_traits>
#include <variant>

#include <catch2/catch_test_macros.hpp>

#include "../application/teletext_page_builder.hpp"
#include "../support/manual_steady_clock.hpp"
#include "../support/recording_diagnostics.hpp"
#include "application/steady_clock.hpp"
#include "application/teletext/page_cache.hpp"
#include "delivery/teletext_feeds.hpp"

using namespace qvn;
using namespace std::chrono_literals;
using application::teletext::TeletextPage;
using application::teletext::TeletextPageCache;

namespace {

/// @brief Makes the pages.
const testing::TeletextPageBuilder build{};
/// @brief The clock of the feeds that read the real time.
const application::SystemSteadyClock system_clock;

/// @brief Makes a page of a magazine and number, with a sub-code, a time stamp and boxed text of one row when asked.
/// @param magazine The magazine.
/// @param number The page number.
/// @param subcode The sub-code.
/// @param pts The time stamp, or none.
/// @param text The boxed text of the row 20.
/// @return The page.
TeletextPage page_of(std::uint8_t magazine, std::uint8_t number, std::uint16_t subcode, std::optional<std::uint64_t> pts = std::nullopt,
    const std::string& text = {})
{
    auto header = build.plain_header(magazine, number);
    header.subcode = subcode;
    header.subtitle = true;
    TeletextPage page(header, pts);
    for (std::size_t at = 0; at < text.size(); ++at) {
        auto& cell = page.at(20, 5 + at);
        cell.character = static_cast<char32_t>(static_cast<unsigned char>(text[at]));
        cell.boxed = true;
    }
    return page;
}

/// @brief Tells whether a text holds a part.
/// @param text The text.
/// @param part The part.
/// @return `true` if it does; otherwise `false`.
bool contains(const std::string& text, const std::string& part)
{
    return text.contains(part);
}

/// @brief Gets the events a step gives, empty for an idle step.
/// @param outcome The step.
/// @return The text.
std::string text_of(const delivery::FeedOutcome& outcome)
{
    return std::visit(
        [](const auto& step) {
            if constexpr (std::is_same_v<std::decay_t<decltype(step)>, delivery::FeedIdle>) {
                return std::string();
            } else {
                return step.text;
            }
        },
        outcome);
}

/// @brief Tells whether a step is idle.
/// @param outcome The step.
/// @return `true` if it is; otherwise `false`.
bool is_idle(const delivery::FeedOutcome& outcome) { return std::holds_alternative<delivery::FeedIdle>(outcome); }

/// @brief Tells whether a step ends the feed.
/// @param outcome The step.
/// @return `true` if it does; otherwise `false`.
bool is_end(const delivery::FeedOutcome& outcome) { return std::holds_alternative<delivery::FeedEnd>(outcome); }

} // namespace

TEST_CASE("An event feed opens at once and tells the sequence it starts from", "[delivery][teletext][feeds]")
{
    testing::RecordingDiagnostics diagnostics;
    TeletextPageCache cache(diagnostics);
    cache.page(page_of(1, 0x10, 0));
    delivery::TeletextEventFeed feed(cache, 5000ms);

    const auto chunk = feed.next();

    CHECK(text_of(chunk) == "event: open\ndata: {\"sequence\":1}\n\n");
    CHECK_FALSE(is_end(chunk));
}

TEST_CASE("An event feed tells each page stored after it started and nothing it started from", "[delivery][teletext][feeds]")
{
    testing::RecordingDiagnostics diagnostics;
    TeletextPageCache cache(diagnostics);
    cache.page(page_of(1, 0x10, 0));
    delivery::TeletextEventFeed feed(cache, 5000ms);
    static_cast<void>(feed.next());

    cache.page(page_of(1, 0x11, 2));
    const auto chunk = feed.next();

    CHECK(text_of(chunk) == "event: page\ndata: {\"page\":\"111\",\"subcode\":\"0002\",\"sequence\":2}\n\n");
    CHECK_FALSE(is_end(chunk));
}

TEST_CASE("An idle event feed writes a comment line", "[delivery][teletext][feeds]")
{
    testing::RecordingDiagnostics diagnostics;
    TeletextPageCache cache(diagnostics);
    delivery::TeletextEventFeed feed(cache, 20ms);
    static_cast<void>(feed.next());

    const auto chunk = feed.next();

    CHECK(is_idle(chunk));
}

TEST_CASE("An event feed ends once the cache is closed and its changes were told", "[delivery][teletext][feeds]")
{
    testing::RecordingDiagnostics diagnostics;
    TeletextPageCache cache(diagnostics);
    delivery::TeletextEventFeed feed(cache, 5000ms);
    static_cast<void>(feed.next());
    cache.page(page_of(1, 0x12, 0));
    cache.close();

    const auto last = feed.next();
    const auto end = feed.next();

    CHECK(contains(text_of(last), "event: page"));
    CHECK_FALSE(is_end(last));
    CHECK(text_of(end).empty());
    CHECK(is_end(end));
    CHECK(is_end(feed.next()));
}

TEST_CASE("An event feed that fell behind says missed and goes on from the latest change", "[delivery][teletext][feeds]")
{
    testing::RecordingDiagnostics diagnostics;
    TeletextPageCache cache(diagnostics);
    delivery::TeletextEventFeed feed(cache, 5000ms);
    static_cast<void>(feed.next());
    for (std::size_t count = 0; count < TeletextPageCache::max_changes + 10; ++count) {
        cache.page(page_of(1, static_cast<std::uint8_t>(count % 200), static_cast<std::uint16_t>(count / 200)));
    }

    const auto chunk = feed.next();
    cache.page(page_of(2, 0x20, 0));
    const auto next = feed.next();

    CHECK(contains(text_of(chunk), "event: missed\ndata: {}\n\n"));
    CHECK_FALSE(contains(text_of(next), "event: missed"));
    CHECK(contains(text_of(next), "\"page\":\"220\""));
}

TEST_CASE("A subtitle feed opens at once with the page it follows", "[delivery][teletext][feeds]")
{
    testing::RecordingDiagnostics diagnostics;
    TeletextPageCache cache(diagnostics);
    delivery::TeletextSubtitleFeed feed(cache, 8, 0x88, system_clock, 5000ms);

    const auto chunk = feed.next();

    CHECK(text_of(chunk) == "event: open\ndata: {\"page\":\"888\"}\n\n");
}

TEST_CASE("A subtitle feed tells a cue when the next page clears it", "[delivery][teletext][feeds]")
{
    testing::RecordingDiagnostics diagnostics;
    TeletextPageCache cache(diagnostics);
    delivery::TeletextSubtitleFeed feed(cache, 8, 0x88, system_clock, 5000ms);
    static_cast<void>(feed.next());

    cache.page(page_of(8, 0x88, 1, 90'000, "Hi"));
    const auto shown = feed.next();
    cache.page(page_of(8, 0x88, 2, 270'000));
    const auto cleared = feed.next();

    CHECK(is_idle(shown));
    CHECK(text_of(cleared) == "event: cue\ndata: {\"start\":90000,\"duration\":180000,\"lines\":[\"Hi\"]}\n\n");
}

TEST_CASE("A subtitle feed leaves out the pages of other numbers and idles", "[delivery][teletext][feeds]")
{
    testing::RecordingDiagnostics diagnostics;
    TeletextPageCache cache(diagnostics);
    delivery::TeletextSubtitleFeed feed(cache, 8, 0x88, system_clock, 5000ms);
    static_cast<void>(feed.next());

    cache.page(page_of(8, 0x77, 1, 90'000, "Hi"));
    const auto chunk = feed.next();

    CHECK(is_idle(chunk));
}

TEST_CASE("A subtitle feed writes the cue still shown when the cache closes, then ends", "[delivery][teletext][feeds]")
{
    testing::RecordingDiagnostics diagnostics;
    TeletextPageCache cache(diagnostics);
    delivery::TeletextSubtitleFeed feed(cache, 8, 0x88, system_clock, 5000ms);
    static_cast<void>(feed.next());
    cache.page(page_of(8, 0x88, 1, 90'000, "Hi"));
    static_cast<void>(feed.next());
    cache.close();

    const auto last = feed.next();

    CHECK(contains(text_of(last), "\"lines\":[\"Hi\"]"));
    CHECK(is_end(last));
}

TEST_CASE("A subtitle feed that fell behind says missed", "[delivery][teletext][feeds]")
{
    testing::RecordingDiagnostics diagnostics;
    TeletextPageCache cache(diagnostics);
    delivery::TeletextSubtitleFeed feed(cache, 8, 0x88, system_clock, 5000ms);
    static_cast<void>(feed.next());
    for (std::size_t count = 0; count < TeletextPageCache::max_changes + 10; ++count) {
        cache.page(page_of(1, static_cast<std::uint8_t>(count % 200), static_cast<std::uint16_t>(count / 200)));
    }

    const auto chunk = feed.next();

    CHECK(contains(text_of(chunk), "event: missed\ndata: {}\n\n"));
    CHECK_FALSE(is_end(chunk));
}

TEST_CASE("An idle subtitle feed writes a comment line and a closed one with nothing to say ends", "[delivery][teletext][feeds]")
{
    testing::RecordingDiagnostics diagnostics;
    TeletextPageCache cache(diagnostics);
    delivery::TeletextSubtitleFeed feed(cache, 8, 0x88, system_clock, 20ms);
    static_cast<void>(feed.next());

    const auto idle = feed.next();
    cache.close();
    const auto end = feed.next();

    CHECK(is_idle(idle));
    CHECK(text_of(end).empty());
    CHECK(is_end(end));
}

TEST_CASE("A subtitle feed tells both cues of a page rewritten twice between two steps", "[delivery][teletext][feeds]")
{
    testing::RecordingDiagnostics diagnostics;
    TeletextPageCache cache(diagnostics);
    delivery::TeletextSubtitleFeed feed(cache, 8, 0x88, system_clock, 5000ms);
    static_cast<void>(feed.next());

    cache.page(page_of(8, 0x88, 1, 90'000, "One"));
    cache.page(page_of(8, 0x88, 1, 180'000, "Two"));
    cache.page(page_of(8, 0x88, 1, 270'000));
    const auto chunk = feed.next();

    CHECK(contains(text_of(chunk), "{\"start\":90000,\"duration\":90000,\"lines\":[\"One\"]}"));
    CHECK(contains(text_of(chunk), "{\"start\":180000,\"duration\":90000,\"lines\":[\"Two\"]}"));
}

TEST_CASE("A subtitle feed tells the cue nobody ended once it has been on show for the longest a cue lasts", "[delivery][teletext][feeds]")
{
    testing::RecordingDiagnostics diagnostics;
    testing::ManualSteadyClock clock;
    TeletextPageCache cache(diagnostics);
    delivery::TeletextSubtitleFeed feed(cache, 8, 0x88, clock, 5ms, 40ms);
    static_cast<void>(feed.next());
    cache.page(page_of(8, 0x88, 1, 90'000, "Hi"));
    CHECK(is_idle(feed.next()));

    clock.advance(39ms);
    CHECK(is_idle(feed.next()));
    clock.advance(1ms);
    const auto told = text_of(feed.next());

    CHECK(contains(told, "{\"start\":90000,\"duration\":900000,\"lines\":[\"Hi\"]}"));
    CHECK(is_idle(feed.next()));
}

TEST_CASE("A cue that a page ended in time is not told a second time when the wait runs out", "[delivery][teletext][feeds]")
{
    testing::RecordingDiagnostics diagnostics;
    testing::ManualSteadyClock clock;
    TeletextPageCache cache(diagnostics);
    delivery::TeletextSubtitleFeed feed(cache, 8, 0x88, clock, 5ms, 20ms);
    static_cast<void>(feed.next());
    cache.page(page_of(8, 0x88, 1, 90'000, "Hi"));
    cache.page(page_of(8, 0x88, 2, 180'000));
    const auto told = text_of(feed.next());
    clock.advance(1h);

    CHECK(contains(told, "\"lines\":[\"Hi\"]"));
    CHECK(is_idle(feed.next()));
}