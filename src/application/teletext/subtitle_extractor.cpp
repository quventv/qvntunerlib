#include "application/teletext/subtitle_extractor.hpp"

#include <utility>

#include "application/teletext/utf8_writer.hpp"

namespace qvn::application::teletext {

void TeletextSubtitleExtractor::page(const TeletextPage& page)
{
    if (page.header().magazine != magazine_ || page.header().page != page_number_) { return; }
    if (!page.pts().has_value()) {
        ++stats_.untimed_pages;
        return;
    }
    auto lines = lines_of(page);
    // The same text without erase is the subtitle still shown.
    if (shown_.has_value() && !lines.empty() && !page.header().erase && lines == shown_->lines &&
        (*page.pts() + pts_range - shown_->start) % pts_range < max_cue_ticks) {
        ++stats_.repeated_pages;
        return;
    }
    end(page.pts());
    if (lines.empty()) {
        ++stats_.clearing_pages;
        return;
    }
    shown_ = Shown{*page.pts(), std::move(lines)};
}

void TeletextSubtitleExtractor::flush()
{
    end(std::nullopt);
}

std::vector<std::string> TeletextSubtitleExtractor::lines_of(const TeletextPage& page) const
{
    const Utf8Writer utf8;
    std::vector<std::string> lines;
    for (std::size_t row = 1; row < TeletextPage::rows; ++row) {
        std::string line;
        for (const TeletextCell& cell : page.row(row)) {
            if (!cell.boxed || cell.size == CellSize::double_height_lower) { continue; }
            if (cell.concealed || cell.mosaic) {
                line.push_back(' ');
                continue;
            }
            utf8.append(line, cell.character);
            if (cell.combining != 0) { utf8.append(line, cell.combining); }
        }
        const auto first = line.find_first_not_of(' ');
        if (first == std::string::npos) { continue; }
        lines.push_back(line.substr(first, line.find_last_not_of(' ') - first + 1));
    }
    return lines;
}

void TeletextSubtitleExtractor::end(std::optional<std::uint64_t> at)
{
    if (!shown_.has_value()) { return; }
    std::uint64_t duration = max_cue_ticks;
    bool capped = true;
    if (at.has_value()) {
        const std::uint64_t elapsed = (*at + pts_range - shown_->start) % pts_range;
        if (elapsed < max_cue_ticks) {
            duration = elapsed;
            capped = false;
        }
    }
    Shown done = std::move(*shown_);
    shown_.reset();
    if (duration == 0) {
        ++stats_.instant_cues;
        return;
    }
    if (capped) { ++stats_.capped_cues; }
    ++stats_.cues;
    sink_.cue(TeletextCue{done.start, duration, std::move(done.lines)});
}

} // namespace qvn::application::teletext