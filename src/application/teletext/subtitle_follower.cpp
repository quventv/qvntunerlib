#include "application/teletext/subtitle_follower.hpp"

#include <utility>

namespace qvn::application::teletext {

TeletextSubtitleFollower::TeletextSubtitleFollower(const TeletextPageCache& cache, std::uint8_t magazine, std::uint8_t page_number, const SteadyClock& clock,
    std::chrono::milliseconds cue_limit)
    : cache_(cache), magazine_(magazine), page_number_(page_number), clock_(clock), cue_limit_(cue_limit), extractor_(magazine, page_number, *this, stats_)
{
}

void TeletextSubtitleFollower::apply(const TeletextChanges& changes)
{
    for (const auto& change : changes.changes) {
        if (change.key.magazine != magazine_ || change.key.page != page_number_) { continue; }
        if (change.page) {
            extractor_.page(*change.page);
        } else if (const auto stored = cache_.find(change.key)) {
            extractor_.page(*stored);
        }
    }
    follow_cue();
}

void TeletextSubtitleFollower::close() { extractor_.flush(); }

void TeletextSubtitleFollower::idle()
{
    if (armed_start_.has_value() && clock_.now() - armed_at_ >= cue_limit_) {
        extractor_.flush();
        follow_cue();
    }
}

std::vector<TeletextCue> TeletextSubtitleFollower::take() { return std::exchange(waiting_, {}); }

void TeletextSubtitleFollower::follow_cue()
{
    const auto showing = extractor_.showing();
    if (showing == armed_start_) { return; }
    armed_start_ = showing;
    armed_at_ = clock_.now();
}

} // namespace qvn::application::teletext