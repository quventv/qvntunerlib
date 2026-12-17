/// @file Fuzzes the extraction of subtitles from pages with any time stamp.
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <string>
#include <vector>

#include "application/teletext/subtitle_extractor.hpp"
#include "application/teletext/teletext_page.hpp"

namespace {

using namespace qvn::application::teletext;

/// @brief Keeps the cues the extractor gives.
class Cues final : public TeletextCueSink {
public:
    /// @inheritdoc
    void cue(const TeletextCue& found) override { cues.push_back(found); }

    /// @brief The cues, in order.
    std::vector<TeletextCue> cues;
};

/// @brief Tells whether a line is a trimmed, non-empty text.
/// @param line The line.
/// @return `true` if it is; otherwise `false`.
bool trimmed(const std::string& line)
{
    return !line.empty() && line.front() != ' ' && line.back() != ' ';
}

} // namespace

/// @brief Runs one input of the fuzzer.
/// @param data The bytes of the input.
/// @param size The number of bytes.
/// @return Always 0.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size)
{
    Cues sink;
    TeletextCueStats stats;
    TeletextSubtitleExtractor extractor(8, 0x88, sink, stats);
    // A unit: flags, time stamp, row, text length.
    constexpr std::size_t unit = 8;
    for (std::size_t at = 0; at + unit <= size; at += unit) {
        const std::uint8_t flags = data[at];
        std::optional<std::uint64_t> pts;
        if ((flags & 1U) != 0) {
            pts = 0;
            for (std::size_t each = 1; each <= 5; ++each) { pts = (*pts << 8) | data[at + each]; }
        }
        const TeletextPageHeader header{.magazine = (flags & 4U) != 0 ? std::uint8_t{7} : std::uint8_t{8}, .page = 0x88, .subcode = 0, .erase = (flags & 2U) != 0,
            .newsflash = false, .subtitle = true, .suppress_header = false, .update = false, .interrupted = false, .inhibit_display = false, .serial = false,
            .national_option = 0};
        TeletextPage page(header, pts);
        const std::size_t row = 1 + data[at + 6] % (TeletextPage::rows - 1);
        for (std::size_t each = 0; each < data[at + 7] % 9U; ++each) {
            auto& cell = page.at(row, 5 + each);
            cell.character = static_cast<char32_t>(U'a' + (data[at + 7] + each) % 26U);
            cell.boxed = true;
        }
        extractor.page(page);
    }
    extractor.flush();
    // Every cue is in range and its lines trimmed.
    for (const TeletextCue& cue : sink.cues) {
        if (cue.start_pts >= TeletextSubtitleExtractor::pts_range) { std::abort(); }
        if (cue.duration_ticks == 0 || cue.duration_ticks > TeletextSubtitleExtractor::max_cue_ticks) { std::abort(); }
        if (cue.lines.empty()) { std::abort(); }
        for (const std::string& line : cue.lines) {
            if (!trimmed(line)) { std::abort(); }
        }
    }
    if (stats.cues != sink.cues.size() || stats.capped_cues > stats.cues || extractor.showing().has_value()) { std::abort(); }
    return 0;
}