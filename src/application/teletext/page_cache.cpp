#include "application/teletext/page_cache.hpp"

#include <algorithm>

namespace qvn::application::teletext {

void TeletextPageCache::page(const TeletextPage& stored)
{
    const TeletextPageKey key{stored.header().magazine, stored.header().page, stored.header().subcode};
    if (key.magazine < TeletextPageKey::first_magazine || key.magazine > TeletextPageKey::last_magazine || key.subcode > TeletextPageKey::last_subcode) {
        diagnostics_.warning("teletext.cache_refused", "A page of magazine {} and sub-code {:04x} is no page and was left out.", static_cast<unsigned>(key.magazine),
            static_cast<unsigned>(key.subcode));
        return;
    }
    const auto snapshot = std::make_shared<const TeletextPage>(stored);
    {
        const std::scoped_lock lock(mutex_);
        if (closed_) { return; }
        if (const auto found = pages_.find(key); found != pages_.end()) {
            found->second.page = snapshot;
        } else {
            if (pages_.size() >= max_pages) { drop_oldest(); }
            pages_.emplace(key, Entry{snapshot});
        }
        recency_.touch(key);
        latest_[{key.magazine, key.page}] = key.subcode;
        ++sequence_;
        changes_.push_back({sequence_, key, snapshot});
        if (changes_.size() > max_changes) { changes_.pop_front(); }
        if (changes_.size() > retained_snapshots) { changes_[changes_.size() - 1 - retained_snapshots].page.reset(); }
    }
    changed_.notify_all();
}

bool TeletextPageCache::empty() const
{
    const std::scoped_lock lock(mutex_);
    return pages_.empty();
}

std::vector<TeletextPageKey> TeletextPageCache::keys() const
{
    const std::scoped_lock lock(mutex_);
    std::vector<TeletextPageKey> found;
    found.reserve(pages_.size());
    for (const auto& [key, entry] : pages_) { found.push_back(key); }
    return found;
}

std::optional<TeletextPage> TeletextPageCache::latest(std::uint8_t magazine, std::uint8_t page_number) const
{
    const std::scoped_lock lock(mutex_);
    const auto subcode = latest_.find({magazine, page_number});
    if (subcode == latest_.end()) { return std::nullopt; }
    return *pages_.at({magazine, page_number, subcode->second}).page;
}

std::optional<TeletextPage> TeletextPageCache::find(const TeletextPageKey& key) const
{
    const std::scoped_lock lock(mutex_);
    const auto found = pages_.find(key);
    if (found == pages_.end()) { return std::nullopt; }
    return *found->second.page;
}

TeletextChanges TeletextPageCache::changes_after(std::uint64_t sequence) const
{
    const std::scoped_lock lock(mutex_);
    TeletextChanges result{.changes = {}, .missed = false, .sequence = sequence_};
    for (const auto& change : changes_) {
        if (change.sequence > sequence) { result.changes.push_back(change); }
    }
    result.missed = !changes_.empty() && changes_.front().sequence > sequence + 1;
    return result;
}

bool TeletextPageCache::wait_for_change(std::uint64_t sequence, std::chrono::milliseconds timeout) const
{
    std::unique_lock lock(mutex_);
    changed_.wait_for(lock, timeout, [&] { return sequence_ > sequence || closed_; });
    return sequence_ > sequence;
}

std::uint64_t TeletextPageCache::sequence() const
{
    const std::scoped_lock lock(mutex_);
    return sequence_;
}

void TeletextPageCache::close()
{
    {
        const std::scoped_lock lock(mutex_);
        if (closed_) { return; }
        closed_ = true;
        diagnostics_.debug("teletext.cache", "The cache closed holding {} pages after {} changes.", pages_.size(), sequence_);
    }
    changed_.notify_all();
}

void TeletextPageCache::release()
{
    {
        const std::scoped_lock lock(mutex_);
        closed_ = true;
        diagnostics_.debug("teletext.cache", "The cache released {} pages after {} changes.", pages_.size(), sequence_);
        pages_.clear();
        latest_.clear();
        recency_.clear();
        for (auto& change : changes_) { change.page.reset(); }
    }
    changed_.notify_all();
}

bool TeletextPageCache::closed() const
{
    const std::scoped_lock lock(mutex_);
    return closed_;
}

void TeletextPageCache::drop_oldest()
{
    const auto oldest = recency_.oldest();
    if (!oldest.has_value()) { return; }
    recency_.erase(*oldest);
    pages_.erase(*oldest);
    diagnostics_.debug("teletext.cache", "Page {}{:02x} sub-code {:04x} was evicted from a cache of {} pages.", static_cast<unsigned>(oldest->magazine),
        static_cast<unsigned>(oldest->page), static_cast<unsigned>(oldest->subcode), max_pages);
    refresh_latest(oldest->magazine, oldest->page);
}

void TeletextPageCache::refresh_latest(std::uint8_t magazine, std::uint8_t page_number)
{
    const auto first = pages_.lower_bound({magazine, page_number, 0});
    std::optional<std::pair<std::uint64_t, std::uint16_t>> best;
    for (auto at = first; at != pages_.end() && at->first.magazine == magazine && at->first.page == page_number; ++at) {
        const auto rank = recency_.rank_of(at->first).value_or(0);
        if (!best.has_value() || rank > best->first) { best = {rank, at->first.subcode}; }
    }
    if (best.has_value()) {
        latest_[{magazine, page_number}] = best->second;
    } else {
        latest_.erase({magazine, page_number});
    }
}

} // namespace qvn::application::teletext