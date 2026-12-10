#include "delivery/teletext_feeds.hpp"

#include <format>
#include <string_view>
#include <utility>

#include "delivery/json_text.hpp"

namespace qvn::delivery {

namespace {

constexpr std::string_view comment = ": keep-alive\n\n";

/// @brief Writes one event of a stream.
std::string event_of(std::string_view name, const std::string& data)
{
    return std::format("event: {}\ndata: {}\n\n", name, data);
}

} // namespace

TeletextEventFeed::TeletextEventFeed(const application::teletext::TeletextPageCache& cache, std::chrono::milliseconds keep_alive)
    : cache_(cache), keep_alive_(keep_alive), seen_(cache.sequence())
{
}

FeedChunk TeletextEventFeed::next()
{
    if (!opened_) {
        opened_ = true;
        return {event_of("open", std::format(R"({{"sequence":{}}})", seen_)), false};
    }
    if (cache_.wait_for_change(seen_, keep_alive_)) {
        const TeletextDocuments documents;
        const auto changes = cache_.changes_after(seen_);
        seen_ = changes.sequence;
        std::string text;
        if (changes.missed) { text += event_of("missed", "{}"); }
        for (const auto& change : changes.changes) { text += event_of("page", documents.change(change.key, change.sequence)); }
        return {std::move(text), false};
    }
    if (cache_.closed()) { return {{}, true}; }
    return {std::string(comment), false};
}

TeletextSubtitleFeed::TeletextSubtitleFeed(const application::teletext::TeletextPageCache& cache, std::uint8_t magazine, std::uint8_t page,
    std::chrono::milliseconds keep_alive)
    : cache_(cache), magazine_(magazine), page_(page), keep_alive_(keep_alive), seen_(cache.sequence()),
      extractor_(magazine, page, cues_, stats_)
{
}

FeedChunk TeletextSubtitleFeed::next()
{
    const TeletextDocuments documents;
    if (!opened_) {
        opened_ = true;
        return {event_of("open", std::format(R"({{"page":{}}})", JsonText().quoted(documents.label(magazine_, page_)))), false};
    }
    std::string text;
    const bool changed = cache_.wait_for_change(seen_, keep_alive_);
    if (changed) {
        const auto changes = cache_.changes_after(seen_);
        seen_ = changes.sequence;
        if (changes.missed) { text += event_of("missed", "{}"); }
        for (const auto& change : changes.changes) {
            if (change.key.magazine != magazine_ || change.key.page != page_) { continue; }
            if (const auto stored = cache_.find(change.key)) { extractor_.page(*stored); }
        }
    } else if (cache_.closed() && !flushed_) {
        extractor_.flush();
        flushed_ = true;
    }
    for (const auto& cue : cues_.waiting) { text += event_of("cue", documents.cue(cue)); }
    cues_.waiting.clear();
    if (!changed && cache_.closed() && flushed_) { return {std::move(text), true}; }
    if (text.empty()) { text = std::string(comment); }
    return {std::move(text), false};
}

} // namespace qvn::delivery