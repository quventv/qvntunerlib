#pragma once

#include <chrono>
#include <cstdint>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "application/teletext/page_cache.hpp"
#include "application/teletext/subtitle_extractor.hpp"
#include "delivery/teletext_documents.hpp"

namespace qvn::delivery {

/// @brief The line an idle stream writes so that a closed connection is noticed.
inline constexpr std::string_view keep_alive_line = ": keep-alive\n\n";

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
/// `missed` event first when changes were lost before they were read, or idle when it saw none; once the cache is closed it gives the
/// last events and ends. The kinds of feed differ in the data of `open`, in what they make of changes and in what they say at the end.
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

    /// @brief Gets the cache the feed follows.
    /// @return The cache.
    [[nodiscard]] const application::teletext::TeletextPageCache& cache() const noexcept { return cache_; }

private:
    /// @brief Where a feed is in its life.
    enum class Phase { opening, streaming, ended };

    [[nodiscard]] FeedOutcome follow();

    const application::teletext::TeletextPageCache& cache_;
    std::chrono::milliseconds keep_alive_;
    std::uint64_t seen_;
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
    [[nodiscard]] std::string open_data(std::uint64_t sequence) const override;
    [[nodiscard]] std::string events_of(const application::teletext::TeletextChanges& changes) override;
    [[nodiscard]] std::string closing_events() override { return {}; }
};

/// @brief Tells the subtitles of one page number as `cue` events.
/// @details A cue is read from the latest page of each change, so after a loss the latest page of each sub-code is what is seen.
class TeletextSubtitleFeed final : public TeletextFeed {
public:
    /// @brief Starts at the latest change of the cache.
    /// @param cache The cache of the session; it must outlive the feed.
    /// @param magazine The magazine of the subtitle page.
    /// @param page The page number.
    /// @param keep_alive The longest a step waits for a change.
    TeletextSubtitleFeed(const application::teletext::TeletextPageCache& cache, std::uint8_t magazine, std::uint8_t page,
        std::chrono::milliseconds keep_alive);

private:
    class Cues final : public application::teletext::TeletextCueSink {
    public:
        void cue(const application::teletext::TeletextCue& found) override { waiting.push_back(found); }

        std::vector<application::teletext::TeletextCue> waiting;
    };

    [[nodiscard]] std::string open_data(std::uint64_t sequence) const override;
    [[nodiscard]] std::string events_of(const application::teletext::TeletextChanges& changes) override;
    [[nodiscard]] std::string closing_events() override;
    [[nodiscard]] std::string take_cues();

    std::uint8_t magazine_;
    std::uint8_t page_;
    Cues cues_;
    application::teletext::TeletextCueStats stats_;
    application::teletext::TeletextSubtitleExtractor extractor_;
};

} // namespace qvn::delivery