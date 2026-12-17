#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "application/steady_clock.hpp"
#include "application/teletext/page_cache.hpp"
#include "application/teletext/subtitle_follower.hpp"
#include "delivery/teletext_documents.hpp"

namespace qvn::delivery {

/// @brief A step of a feed that has events to write.
struct FeedText {
    /// @brief The events, each ended by a blank line.
    std::string text;
};

/// @brief A step of a feed that saw nothing within the keep-alive time.
struct FeedIdle {};

/// @brief The last step of a feed: the cache is closed and what was left to say is in the text, which may be empty.
struct FeedEnd {
    /// @brief The events still to write.
    std::string text;
};

/// @brief What a step of a feed gives.
using FeedOutcome = std::variant<FeedText, FeedIdle, FeedEnd>;

/// @brief Produces the events of a stream over the teletext cache of one channel, one step at a time.
/// @details The first step is the `open` event and returns at once, so the client knows the stream is live however quiet the channel
/// is. Every later step waits at most the keep-alive time for a change in the cache: it gives the events of the changes it saw, with a
/// `missed` event first when changes were lost before they were read, or idle when it saw none (or only what `idle_events` says); once the cache
/// is closed it gives the last events and ends. The kinds of feed differ in the data of `open`, in what they make of changes and in what they say at the end.
/// A feed is called from one thread.
class TeletextFeed {
public:
    virtual ~TeletextFeed() = default;
    TeletextFeed(const TeletextFeed&) = delete;
    TeletextFeed& operator=(const TeletextFeed&) = delete;

    /// @brief Takes the next step.
    /// @return What to write now; after the end it keeps giving the end with nothing to say.
    [[nodiscard]] FeedOutcome next();

protected:
    /// @brief Starts at the latest change of the cache.
    /// @param cache The cache of the session; it must outlive the feed.
    /// @param keep_alive The longest a step waits for a change.
    TeletextFeed(const application::teletext::TeletextPageCache& cache, std::chrono::milliseconds keep_alive);

    /// @brief Gets the JSON data of the `open` event.
    /// @param sequence The latest change of the cache when the feed started.
    /// @return The JSON object.
    [[nodiscard]] virtual std::string open_data(std::uint64_t sequence) const = 0;

    /// @brief Makes the events of a batch of changes.
    /// @param changes The changes since the previous step, in order.
    /// @return The events, or nothing.
    [[nodiscard]] virtual std::string events_of(const application::teletext::TeletextChanges& changes) = 0;

    /// @brief Makes the events still to say when the cache closes.
    /// @return The events, or nothing.
    [[nodiscard]] virtual std::string closing_events() = 0;

    /// @brief Makes the keep-alive events due while nothing changed.
    /// @return The events; nothing when idle.
    [[nodiscard]] virtual std::string idle_events() = 0;

    /// @brief Gets the cache the feed follows.
    /// @return The cache.
    [[nodiscard]] const application::teletext::TeletextPageCache& cache() const noexcept { return cache_; }

private:
    /// @brief Where a feed is in its life.
    enum class Phase {
        /// @brief The `open` event is still to be written.
        opening,
        /// @brief The feed follows the changes of the cache.
        streaming,
        /// @brief The cache closed and the end was given.
        ended,
    };

    /// @brief Waits for a change and writes what it brings.
    /// @return The step.
    [[nodiscard]] FeedOutcome follow();

    /// @brief Gives the step of a wait in which nothing changed.
    /// @return The keep-alive events due, or an idle step.
    [[nodiscard]] FeedOutcome quiet();

    /// @brief The cache the feed follows.
    const application::teletext::TeletextPageCache& cache_;
    /// @brief The longest a step waits for a change.
    std::chrono::milliseconds keep_alive_;
    /// @brief The latest change the feed has seen.
    std::uint64_t seen_;
    /// @brief Where the feed is in its life.
    Phase phase_ = Phase::opening;
};

/// @brief Tells each page stored in the cache: `page` events.
class TeletextEventFeed final : public TeletextFeed {
public:
    /// @brief Starts at the latest change of the cache.
    /// @param cache The cache of the session; it must outlive the feed.
    /// @param keep_alive The longest a step waits for a change.
    TeletextEventFeed(const application::teletext::TeletextPageCache& cache, std::chrono::milliseconds keep_alive)
        : TeletextFeed(cache, keep_alive)
    {
    }

private:
    /// @inheritdoc
    [[nodiscard]] std::string open_data(std::uint64_t sequence) const override;
    /// @inheritdoc
    [[nodiscard]] std::string events_of(const application::teletext::TeletextChanges& changes) override;
    /// @inheritdoc
    [[nodiscard]] std::string closing_events() override { return {}; }
    /// @inheritdoc
    [[nodiscard]] std::string idle_events() override { return {}; }
};

/// @brief Tells the subtitles of one page number as `cue` events.
/// @details Each change that stored a page of the number gives its cues, up to the changes the cache retains. A cue no page has ended is told after `cue_limit`.
class TeletextSubtitleFeed final : public TeletextFeed {
public:
    /// @brief Starts at the latest change of the cache.
    /// @param cache The cache of the session; it must outlive the feed.
    /// @param magazine The magazine of the subtitle page.
    /// @param page The page number.
    /// @param clock Measures cue time; must outlive the feed.
    /// @param keep_alive The longest a step waits for a change.
    /// @param cue_limit Longest cue time without an ending page.
    TeletextSubtitleFeed(const application::teletext::TeletextPageCache& cache, std::uint8_t magazine, std::uint8_t page,
        const application::SteadyClock& clock, std::chrono::milliseconds keep_alive,
        std::chrono::milliseconds cue_limit = application::teletext::TeletextSubtitleExtractor::max_cue_time);

private:
    /// @inheritdoc
    [[nodiscard]] std::string open_data(std::uint64_t sequence) const override;
    /// @inheritdoc
    [[nodiscard]] std::string events_of(const application::teletext::TeletextChanges& changes) override;
    /// @inheritdoc
    [[nodiscard]] std::string closing_events() override;
    /// @inheritdoc
    [[nodiscard]] std::string idle_events() override;

    /// @brief Writes the cues the follower holds as `cue` events.
    /// @return The events, or nothing.
    [[nodiscard]] std::string take_cues();

    /// @brief The magazine of the subtitle page.
    std::uint8_t magazine_;
    /// @brief The number of the subtitle page.
    std::uint8_t page_;
    /// @brief Finds the cues in the changes.
    application::teletext::TeletextSubtitleFollower follower_;
};

} // namespace qvn::delivery