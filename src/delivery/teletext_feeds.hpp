#pragma once

#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

#include "application/teletext/page_cache.hpp"
#include "application/teletext/subtitle_extractor.hpp"
#include "delivery/teletext_documents.hpp"

namespace qvn::delivery {

/// @brief What a feed has to write to its stream now.
struct FeedChunk {
    /// @brief The bytes of events or comments, empty when there is nothing to write.
    std::string text;
    /// @brief Whether the stream is over once the text is written.
    bool done = false;
};

/// @brief Produces the text of an event stream of the teletext of one channel, one step at a time.
/// @details The first step is the `open` event and returns at once, so the client knows the stream is live however quiet the channel
/// is. Every later step waits at most the keep-alive time for a change in the cache and returns what it saw, a comment line if it saw
/// nothing, or the last text with `done` when the cache is closed. A feed is called from one thread.
class TeletextFeed {
public:
    virtual ~TeletextFeed() = default;
    TeletextFeed(const TeletextFeed&) = delete;
    TeletextFeed& operator=(const TeletextFeed&) = delete;

    /// @brief Takes the next step.
    /// @return The text to write and whether the stream ends.
    [[nodiscard]] virtual FeedChunk next() = 0;

protected:
    TeletextFeed() = default;
};

/// @brief Tells each page stored in the cache: `page` events, and `missed` when changes were lost before they were read.
class TeletextEventFeed final : public TeletextFeed {
public:
    /// @brief Starts at the latest change of the cache.
    /// @param cache The cache of the session; it must outlive the feed.
    /// @param keep_alive The longest a step waits for a change.
    TeletextEventFeed(const application::teletext::TeletextPageCache& cache, std::chrono::milliseconds keep_alive);

    /// @inheritdoc
    [[nodiscard]] FeedChunk next() override;

private:
    const application::teletext::TeletextPageCache& cache_;
    std::chrono::milliseconds keep_alive_;
    std::uint64_t seen_;
    bool opened_ = false;
};

/// @brief Tells the subtitles of one page number as `cue` events, and `missed` when changes were lost before they were read.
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

    /// @inheritdoc
    [[nodiscard]] FeedChunk next() override;

private:
    class Cues final : public application::teletext::TeletextCueSink {
    public:
        void cue(const application::teletext::TeletextCue& found) override { waiting.push_back(found); }

        std::vector<application::teletext::TeletextCue> waiting;
    };

    const application::teletext::TeletextPageCache& cache_;
    std::uint8_t magazine_;
    std::uint8_t page_;
    std::chrono::milliseconds keep_alive_;
    std::uint64_t seen_;
    Cues cues_;
    application::teletext::TeletextCueStats stats_;
    application::teletext::TeletextSubtitleExtractor extractor_;
    bool opened_ = false;
    bool flushed_ = false;
};

} // namespace qvn::delivery