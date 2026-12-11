#include "application/device_roster.hpp"

#include <algorithm>
#include <initializer_list>
#include <string>
#include <utility>

namespace qvn::application {

bool DeviceRoster::same_device(const TunerDevice& left, const TunerDevice& right) noexcept
{
    if (!left.identity.empty() && !right.identity.empty()) { return left.identity == right.identity; }
    return left.name == right.name && left.detail == right.detail && left.vendor_id == right.vendor_id && left.product_id == right.product_id;
}

std::vector<DeviceRoster::Update> DeviceRoster::merge(std::span<const TunerDevice> listed)
{
    const std::scoped_lock lock(mutex_);
    std::vector<bool> claimed(entries_.size(), false);
    std::vector<std::optional<std::size_t>> placed(listed.size());
    std::vector<Update> removals;
    std::vector<Update> additions;
    std::vector<std::size_t> unplaced;

    // A device the roster knows takes its own position, a present one before one that was gone, so twins keep their places.
    for (std::size_t position = 0; position < listed.size(); ++position) {
        std::optional<std::size_t> found;
        for (const bool wanted_present : {true, false}) {
            for (std::size_t at = 0; at < entries_.size() && !found; ++at) {
                if (!claimed[at] && entries_[at].present == wanted_present && same_device(entries_[at].device, listed[position])) { found = at; }
            }
            if (found) { break; }
        }
        if (!found) {
            unplaced.push_back(position);
            continue;
        }
        Entry& entry = entries_[*found];
        claimed[*found] = true;
        placed[position] = found;
        if (!entry.present) {
            entry.present = true;
            entry.failed = false;
            entry.gone_at = 0;
            additions.push_back({Change::added, *found});
        }
        // A listing that gives no identity does not make the roster forget the one it learned.
        std::string identity = std::move(entry.device.identity);
        entry.device = listed[position];
        if (entry.device.identity.empty()) { entry.device.identity = std::move(identity); }
    }

    for (std::size_t at = 0; at < entries_.size(); ++at) {
        if (claimed[at] || !entries_[at].present) { continue; }
        entries_[at].present = false;
        entries_[at].gone_at = ++departures_;
        removals.push_back({Change::removed, at});
    }

    for (const std::size_t position : unplaced) {
        std::optional<std::size_t> slot;
        if (entries_.size() < most) {
            entries_.push_back(Entry{listed[position], true, false, 0});
            claimed.push_back(true);
            slot = entries_.size() - 1;
        } else {
            for (std::size_t at = 0; at < entries_.size(); ++at) {
                if (claimed[at] || entries_[at].present) { continue; }
                if (!slot || entries_[at].gone_at < entries_[*slot].gone_at) { slot = at; }
            }
            if (slot) {
                entries_[*slot] = Entry{listed[position], true, false, 0};
                claimed[*slot] = true;
            }
        }
        placed[position] = slot;
        if (slot) { additions.push_back({Change::added, *slot}); }
    }

    placed_ = std::move(placed);
    std::ranges::sort(additions, {}, &Update::ordinal);
    removals.insert(removals.end(), additions.begin(), additions.end());
    return removals;
}

std::optional<std::size_t> DeviceRoster::ordinal_of(std::size_t position) const
{
    const std::scoped_lock lock(mutex_);
    return position < placed_.size() ? placed_[position] : std::nullopt;
}

void DeviceRoster::note_failure(std::size_t ordinal)
{
    const std::scoped_lock lock(mutex_);
    if (ordinal < entries_.size()) { entries_[ordinal].failed = true; }
}

void DeviceRoster::note_success(std::size_t ordinal)
{
    const std::scoped_lock lock(mutex_);
    if (ordinal < entries_.size()) { entries_[ordinal].failed = false; }
}

std::vector<DeviceRoster::Entry> DeviceRoster::entries() const
{
    const std::scoped_lock lock(mutex_);
    return entries_;
}

} // namespace qvn::application
