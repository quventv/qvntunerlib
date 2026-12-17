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
    if (repeats_shown(page, lines)) {
        ++stats_.repeated_pages;
        return;
    }
    const Pts stamp(*page.pts());
    end(stamp);
    if (lines.empty()) {
        ++stats_.clearing_pages;
        return;
    }
    shown_ = Shown{stamp, std::move(lines)};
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

bool TeletextSubtitleExtractor::repeats_shown(const TeletextPage& page, const std::vector<std::string>& lines) const
{
    // Unerased same text inside the longest cue is still shown.
    const auto at = page.pts();
    return shown_.has_value() && at.has_value() && !lines.empty() && !page.header().erase && lines == shown_->lines &&
           Pts(*at).since(shown_->start) < max_cue_ticks;
}

TeletextSubtitleExtractor::CueLength TeletextSubtitleExtractor::length_of(Pts start, std::optional<Pts> at) noexcept
{
    if (!at.has_value()) { return {CueLength::Kind::capped, max_cue_ticks}; }
    const std::uint64_t elapsed = at->since(start);
    if (elapsed < max_cue_ticks) { return {CueLength::Kind::measured, elapsed}; }
    return {CueLength::Kind::capped, max_cue_ticks};
}

void TeletextSubtitleExtractor::end(std::optional<Pts> at)
{
    if (!shown_.has_value()) { return; }
    Shown done = std::move(*shown_);
    shown_.reset();
    const CueLength length = length_of(done.start, at);
    if (length.ticks == 0) {
        ++stats_.instant_cues;
        return;
    }
    if (length.kind == CueLength::Kind::capped) { ++stats_.capped_cues; }
    ++stats_.cues;
    sink_.cue(TeletextCue{done.start.ticks(), length.ticks, std::move(done.lines)});
}

} // namespace qvn::application::teletext