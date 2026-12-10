#include "delivery/teletext_feeds.hpp"

#include <format>
#include <utility>

#include "delivery/json_text.hpp"
#include "delivery/server_sent_events.hpp"

namespace qvn::delivery {

namespace {

/// @brief Writes one named event of a stream.
std::string event_of(std::string_view name, std::string_view data)
{
    return ServerSentEvents().event(name, data);
}

} // namespace

TeletextFeed::TeletextFeed(const application::teletext::TeletextPageCache& cache, std::chrono::milliseconds keep_alive)
    : cache_(cache), keep_alive_(keep_alive), seen_(cache.sequence())
{
}

FeedOutcome TeletextFeed::next()
{
    switch (phase_) {
    case Phase::opening:
        phase_ = Phase::streaming;
        return FeedText{event_of("open", open_data(seen_))};
    case Phase::streaming: return follow();
    case Phase::ended: return FeedEnd{};
    }
    std::unreachable();
}

FeedOutcome TeletextFeed::follow()
{
    if (cache_.wait_for_change(seen_, keep_alive_)) {
        const auto changes = cache_.changes_after(seen_);
        seen_ = changes.sequence;
        std::string text = changes.missed ? event_of("missed", "{}") : std::string();
        text += events_of(changes);
        if (text.empty()) { return quiet(); }
        return FeedText{std::move(text)};
    }
    if (cache_.closed()) {
        phase_ = Phase::ended;
        return FeedEnd{closing_events()};
    }
    return quiet();
}

FeedOutcome TeletextFeed::quiet()
{
    std::string text = idle_events();
    if (text.empty()) { return FeedIdle{}; }
    return FeedText{std::move(text)};
}

std::string TeletextEventFeed::open_data(std::uint64_t sequence) const
{
    return std::format(R"({{"sequence":{}}})", sequence);
}

std::string TeletextEventFeed::events_of(const application::teletext::TeletextChanges& changes)
{
    const TeletextDocuments documents;
    std::string text;
    for (const auto& change : changes.changes) { text += event_of("page", documents.change(change.key, change.sequence)); }
    return text;
}

TeletextSubtitleFeed::TeletextSubtitleFeed(const application::teletext::TeletextPageCache& cache, std::uint8_t magazine, std::uint8_t page,
    const application::SteadyClock& clock, std::chrono::milliseconds keep_alive, std::chrono::milliseconds cue_limit)
    : TeletextFeed(cache, keep_alive), magazine_(magazine), clock_(clock), cue_limit_(cue_limit), page_(page), extractor_(magazine, page, cues_, stats_)
{
}

std::string TeletextSubtitleFeed::open_data(std::uint64_t) const
{
    return std::format(R"({{"page":{}}})", JsonText().quoted(TeletextDocuments().label(magazine_, page_)));
}

std::string TeletextSubtitleFeed::events_of(const application::teletext::TeletextChanges& changes)
{
    for (const auto& change : changes.changes) {
        if (change.key.magazine != magazine_ || change.key.page != page_) { continue; }
        if (change.page) {
            extractor_.page(*change.page);
        } else if (const auto stored = cache().find(change.key)) {
            extractor_.page(*stored);
        }
    }
    follow_cue();
    return take_cues();
}

std::string TeletextSubtitleFeed::closing_events()
{
    extractor_.flush();
    return take_cues();
}

std::string TeletextSubtitleFeed::idle_events()
{
    if (armed_start_.has_value() && clock_.now() - armed_at_ >= cue_limit_) {
        extractor_.flush();
        follow_cue();
    }
    return take_cues();
}

void TeletextSubtitleFeed::follow_cue()
{
    const auto showing = extractor_.showing();
    if (showing == armed_start_) { return; }
    armed_start_ = showing;
    armed_at_ = clock_.now();
}

std::string TeletextSubtitleFeed::take_cues()
{
    const TeletextDocuments documents;
    std::string text;
    for (const auto& cue : cues_.waiting) { text += event_of("cue", documents.cue(cue)); }
    cues_.waiting.clear();
    return text;
}

} // namespace qvn::delivery