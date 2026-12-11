#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <vector>

#include "application/steady_clock.hpp"
#include "application/teletext/page_cache.hpp"
#include "application/teletext/subtitle_extractor.hpp"

namespace qvn::application::teletext {

/// @brief Follows the subtitles of one page number over the changes of a cache and gives the cues as they end.
/// @details The one reading of subtitles that a stream of the HTTP interface and a subscription of the library share. A cue no page has
/// ended is given after the limit of cue time, which `idle` measures on the clock it was given. A follower is used from one thread.
class TeletextSubtitleFollower final : public TeletextCueSink {
public:
    /// @brief Makes a follower.
    /// @param cache The cache whose pages are read; it must outlive the follower.
    /// @param magazine The magazine of the subtitle page, 1 to 8.
    /// @param page_number The number of the subtitle page.
    /// @param clock Measures cue time; it must outlive the follower.
    /// @param cue_limit The longest a cue is shown when no page ends it.
    TeletextSubtitleFollower(const TeletextPageCache& cache, std::uint8_t magazine, std::uint8_t page_number, const SteadyClock& clock,
        std::chrono::milliseconds cue_limit = TeletextSubtitleExtractor::max_cue_time);

    TeletextSubtitleFollower(const TeletextSubtitleFollower&) = delete;
    TeletextSubtitleFollower& operator=(const TeletextSubtitleFollower&) = delete;

    /// @brief Reads the pages of the chosen number that the changes stored.
    /// @param changes The changes since the previous call, in order.
    void apply(const TeletextChanges& changes);

    /// @brief Ends the subtitle on show, for a cache that closed.
    void close();

    /// @brief Ends the subtitle on show when no page has ended it within the limit of cue time.
    void idle();

    /// @brief Takes the cues found since the previous call.
    /// @return The cues, in the order they were shown.
    [[nodiscard]] std::vector<TeletextCue> take();

    /// @inheritdoc
    void cue(const TeletextCue& found) override { waiting_.push_back(found); }

private:
    void follow_cue();

    const TeletextPageCache& cache_;
    std::uint8_t magazine_;
    std::uint8_t page_number_;
    const SteadyClock& clock_;
    std::chrono::milliseconds cue_limit_;
    std::optional<std::uint64_t> armed_start_;
    SteadyClock::time_point armed_at_;
    std::vector<TeletextCue> waiting_;
    TeletextCueStats stats_;
    TeletextSubtitleExtractor extractor_;
};

} // namespace qvn::application::teletext