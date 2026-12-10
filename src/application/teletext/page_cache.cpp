#include "application/teletext/page_cache.hpp"

#include <algorithm>

namespace qvn::application::teletext {

void TeletextPageCache::page(const TeletextPage& stored)
{
    const TeletextPageKey key{stored.header().magazine, stored.header().page, stored.header().subcode};
    {
        const std::scoped_lock lock(mutex_);
        if (closed_) { return; }
        ++stamp_;
        if (const auto found = pages_.find(key); found != pages_.end()) {
            found->second = Entry{stored, stamp_};
        } else {
            if (pages_.size() >= max_pages) { drop_oldest(); }
            pages_.emplace(key, Entry{stored, stamp_});
        }
        latest_[{key.magazine, key.page}] = key.subcode;
        ++sequence_;
        changes_.push_back({sequence_, key});
        if (changes_.size() > max_changes) { changes_.pop_front(); }
    }
    changed_.notify_all();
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
    return pages_.at({magazine, page_number, subcode->second}).page;
}

std::optional<TeletextPage> TeletextPageCache::find(const TeletextPageKey& key) const
{
    const std::scoped_lock lock(mutex_);
    const auto found = pages_.find(key);
    if (found == pages_.end()) { return std::nullopt; }
    return found->second.page;
}

TeletextChanges TeletextPageCache::changes_after(std::uint64_t sequence) const
{
    const std::scoped_lock lock(mutex_);
    TeletextChanges result{{}, false, sequence_};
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
        closed_ = true;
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
    const auto oldest = std::ranges::min_element(pages_, std::ranges::less{}, [](const auto& each) { return each.second.stamp; });
    const TeletextPageKey key = oldest->first;
    pages_.erase(oldest);
    refresh_latest(key.magazine, key.page);
}

void TeletextPageCache::refresh_latest(std::uint8_t magazine, std::uint8_t page_number)
{
    const auto first = pages_.lower_bound({magazine, page_number, 0});
    std::optional<std::pair<std::uint64_t, std::uint16_t>> best;
    for (auto at = first; at != pages_.end() && at->first.magazine == magazine && at->first.page == page_number; ++at) {
        if (!best.has_value() || at->second.stamp > best->first) { best = {at->second.stamp, at->first.subcode}; }
    }
    if (best.has_value()) {
        latest_[{magazine, page_number}] = best->second;
    } else {
        latest_.erase({magazine, page_number});
    }
}

} // namespace qvn::application::teletext