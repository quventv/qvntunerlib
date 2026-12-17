#include "delivery/teletext_feeds.hpp"

#include <format>
#include <utility>

#include "delivery/json_text.hpp"
#include "delivery/server_sent_events.hpp"

namespace qvn::delivery {

namespace {

/// @brief Writes one named event of a stream.
/// @param name The name of the event.
/// @param data The data.
/// @return The frame.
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
    : TeletextFeed(cache, keep_alive), magazine_(magazine), page_(page), follower_(cache, magazine, page, clock, cue_limit)
{
}

std::string TeletextSubtitleFeed::open_data(std::uint64_t) const
{
    return std::format(R"({{"page":{}}})", JsonText().quoted(TeletextDocuments().label(magazine_, page_)));
}

std::string TeletextSubtitleFeed::events_of(const application::teletext::TeletextChanges& changes)
{
    follower_.apply(changes);
    return take_cues();
}

std::string TeletextSubtitleFeed::closing_events()
{
    follower_.close();
    return take_cues();
}

std::string TeletextSubtitleFeed::idle_events()
{
    follower_.idle();
    return take_cues();
}

std::string TeletextSubtitleFeed::take_cues()
{
    const TeletextDocuments documents;
    std::string text;
    for (const auto& cue : follower_.take()) { text += event_of("cue", documents.cue(cue)); }
    return text;
}

} // namespace qvn::delivery