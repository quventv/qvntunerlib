#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "application/teletext/page_assembler.hpp"
#include "application/teletext/pts.hpp"

namespace qvn::application::teletext {

/// @brief Holds one subtitle: the lines it shows, from when and for how long.
struct TeletextCue {
    /// @brief The presentation time stamp of the page that showed it, in 90 kHz ticks of 33 bits.
    std::uint64_t start_pts;
    /// @brief How long it is shown, in 90 kHz ticks.
    std::uint64_t duration_ticks;
    /// @brief The lines of text, in UTF-8, none empty.
    std::vector<std::string> lines;

    /// @brief Compares two cues.
    /// @param left The first cue.
    /// @param right The second cue.
    /// @return `true` if every field is equal.
    [[nodiscard]] friend bool operator==(const TeletextCue& left, const TeletextCue& right) noexcept = default;
};

/// @brief Receives the subtitles an extractor finds, in the order they were shown.
class TeletextCueSink {
public:
    virtual ~TeletextCueSink() = default;

    /// @brief Takes one cue.
    /// @param cue The cue, valid during the call.
    virtual void cue(const TeletextCue& cue) = 0;

protected:
    TeletextCueSink() = default;
    TeletextCueSink(const TeletextCueSink&) = default;
    TeletextCueSink& operator=(const TeletextCueSink&) = default;
};

/// @brief Counts what the extraction of subtitles did, for the caller to report.
struct TeletextCueStats {
    /// @brief The cues handed to the sink.
    std::uint64_t cues = 0;
    /// @brief The pages of the chosen number that had no time stamp and were left out.
    std::uint64_t untimed_pages = 0;
    /// @brief The pages of the chosen number with no boxed text, which clear the subtitle shown.
    std::uint64_t clearing_pages = 0;
    /// @brief The cues cut to `TeletextSubtitleExtractor::max_cue_ticks` because no page ended them.
    std::uint64_t capped_cues = 0;
    /// @brief The cues of no duration, which were dropped.
    std::uint64_t instant_cues = 0;
    /// @brief The retransmissions of the subtitle on show, with the same text and no erase, which kept its cue whole.
    std::uint64_t repeated_pages = 0;
};

/// @brief Turns the pages of one subtitle page number into timed text.
/// @details A page of the chosen magazine and number gives its boxed text, line by line, with the sextants of mosaics
/// and concealed characters shown as spaces; the lower half of a double height character adds nothing. A page with no
/// boxed text clears the subtitle shown. A subtitle ends at the time stamp of the next page of that number, or after
/// `max_cue_ticks` when none comes. Time stamps count 33 bits and may wrap.
class TeletextSubtitleExtractor final : public TeletextPageSink {
public:
    /// @brief The longest a subtitle is shown when no page ends it: ten seconds of the 90 kHz clock.
    static constexpr std::uint64_t max_cue_ticks = 10ULL * 90'000ULL;
    /// @brief The same limit as real time.
    static constexpr std::chrono::milliseconds max_cue_time{10'000};
    static_assert(max_cue_time.count() * 90 == static_cast<long long>(max_cue_ticks), "both spell the same ten seconds");
    /// @brief The size of the time stamp range: 33 bits.
    static constexpr std::uint64_t pts_range = Pts::range;

    /// @brief Makes an extractor.
    /// @param magazine The magazine of the subtitle page, 1 to 8.
    /// @param page_number The number of the subtitle page.
    /// @param sink Takes the cues; it must outlive the extractor.
    /// @param stats Counts what was done; it must outlive the extractor.
    TeletextSubtitleExtractor(std::uint8_t magazine, std::uint8_t page_number, TeletextCueSink& sink, TeletextCueStats& stats) noexcept
        : magazine_(magazine), page_number_(page_number), sink_(sink), stats_(stats)
    {
    }

    /// @brief Takes one page.
    /// @param page The page; pages of another number are left.
    void page(const TeletextPage& page) override;

    /// @brief Ends the subtitle on show.
    void flush();

    /// @brief Gets when the subtitle on show began.
    /// @return Its time stamp in 90 kHz ticks, or nothing when no subtitle is on show.
    [[nodiscard]] std::optional<std::uint64_t> showing() const noexcept
    {
        return shown_.has_value() ? std::optional<std::uint64_t>(shown_->start.ticks()) : std::nullopt;
    }

private:
    /// @brief The subtitle on show.
    struct Shown {
        /// @brief The time stamp of the page that showed it.
        Pts start;
        /// @brief The lines of text.
        std::vector<std::string> lines;
    };

    /// @brief How long a cue lasted and whether a page measured it or the limit did.
    struct CueLength {
        /// @brief Names what ended the cue.
        enum class Kind {
            /// @brief A later page ended it.
            measured,
            /// @brief No page did within the limit.
            capped,
        };

        /// @brief What ended the cue.
        Kind kind;
        /// @brief How long it lasted, in 90 kHz ticks.
        std::uint64_t ticks;
    };

    /// @brief Reads the boxed lines of a page.
    /// @param page The page.
    /// @return The lines, trimmed, with none empty.
    [[nodiscard]] std::vector<std::string> lines_of(const TeletextPage& page) const;

    /// @brief Tells whether a page shows again the text that is already shown.
    /// @details A page without a time stamp never repeats it: nothing measures it against the longest cue. `page` counts such a page as
    /// untimed before it asks, and leaves the subtitle shown alone.
    /// @param page The page.
    /// @param lines The boxed lines of the page.
    /// @return `true` for a page that is not erased, with the same lines, inside the longest cue.
    [[nodiscard]] bool repeats_shown(const TeletextPage& page, const std::vector<std::string>& lines) const;

    /// @brief Measures how long a cue lasted.
    /// @param start The time stamp of the page that showed it.
    /// @param at The time stamp of the page that ended it, or nothing when none did.
    /// @return The length, capped at `max_cue_ticks`.
    [[nodiscard]] static CueLength length_of(Pts start, std::optional<Pts> at) noexcept;

    /// @brief Ends the subtitle on show, handing it on unless it lasted no time.
    /// @param at The time stamp of the page that ended it, or nothing when none did.
    void end(std::optional<Pts> at);

    /// @brief The magazine of the subtitle page.
    std::uint8_t magazine_;
    /// @brief The number of the subtitle page.
    std::uint8_t page_number_;
    /// @brief Takes the cues.
    TeletextCueSink& sink_;
    /// @brief Counts what was done.
    TeletextCueStats& stats_;
    /// @brief The subtitle on show, if any.
    std::optional<Shown> shown_;
};

} // namespace qvn::application::teletext