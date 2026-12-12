#include "application/recording_book.hpp"

#include <algorithm>
#include <utility>

namespace qvn::application {

RecordingBook::Iterator RecordingBook::find(std::string_view id)
{
    if (id.size() != id_length) { return entries_.end(); }
    auto found = entries_.end();
    for (auto at = entries_.begin(); at != entries_.end(); ++at) {
        unsigned difference = 0;
        for (std::size_t digit = 0; digit < id_length; ++digit) {
            difference |= static_cast<unsigned>(at->first[digit] ^ id[digit]);
        }
        if (difference == 0) { found = at; }
    }
    return found;
}

void RecordingBook::add(const RecordingLease& info, Channel channel, Lease<RecordingClaim> lease, Clock::time_point deadline)
{
    entries_.emplace(info.id, std::make_shared<Entry>(info, std::move(channel), std::move(lease), deadline));
}

std::vector<RecordingLease> RecordingBook::list() const
{
    std::vector<RecordingLease> leases;
    leases.reserve(entries_.size());
    for (const auto& [id, entry] : entries_) { leases.push_back(entry->info); }
    return leases;
}

std::vector<RecordingBook::Iterator> RecordingBook::expired(std::optional<Clock::time_point> now)
{
    std::vector<Iterator> out;
    for (auto at = entries_.begin(); at != entries_.end(); ++at) {
        if (at->second->active_streams == 0 && (!now || at->second->deadline <= *now)) { out.push_back(at); }
    }
    return out;
}

std::optional<RecordingBook::Clock::time_point> RecordingBook::earliest_deadline() const
{
    std::optional<Clock::time_point> earliest;
    for (const auto& [id, entry] : entries_) {
        if (entry->active_streams == 0 && (!earliest || entry->deadline < *earliest)) { earliest = entry->deadline; }
    }
    return earliest;
}

std::optional<std::uint32_t> RecordingBook::channel_on(std::size_t tuner) const
{
    std::optional<std::uint32_t> channel;
    for (const auto& [id, entry] : entries_) {
        if (entry->info.tuner == tuner) { channel = entry->info.channel; }
    }
    return channel;
}

std::size_t RecordingBook::tuner_span() const
{
    std::size_t span = 0;
    for (const auto& [id, entry] : entries_) { span = (std::max)(span, entry->info.tuner + 1); }
    return span;
}

} // namespace qvn::application
