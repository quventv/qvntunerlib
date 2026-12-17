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

std::optional<std::size_t> DeviceRoster::find(const Pass& pass, const TunerDevice& device) const
{
    // Known devices keep position; present ones precede gone ones.
    for (const bool wanted_present : {true, false}) {
        for (std::size_t at = 0; at < entries_.size(); ++at) {
            if (!pass.claimed[at] && entries_[at].present == wanted_present && same_device(entries_[at].device, device)) { return at; }
        }
    }
    return std::nullopt;
}

void DeviceRoster::keep(Pass& pass, std::span<const TunerDevice> listed)
{
    for (std::size_t position = 0; position < listed.size(); ++position) {
        const auto found = find(pass, listed[position]);
        if (!found) {
            pass.unplaced.push_back(position);
            continue;
        }
        Entry& entry = entries_[*found];
        pass.claimed[*found] = true;
        pass.placed[position] = found;
        if (!entry.present) {
            entry.present = true;
            entry.gone_at = 0;
            pass.additions.push_back({Change::added, *found});
        }
        // A listing without identity keeps the identity already learned.
        std::string identity = std::move(entry.device.identity);
        entry.device = listed[position];
        if (entry.device.identity.empty()) { entry.device.identity = std::move(identity); }
    }
}

void DeviceRoster::retire(Pass& pass)
{
    for (std::size_t at = 0; at < entries_.size(); ++at) {
        if (pass.claimed[at] || !entries_[at].present) { continue; }
        entries_[at].present = false;
        entries_[at].gone_at = ++departures_;
        pass.removals.push_back({Change::removed, at});
    }
}

std::optional<std::size_t> DeviceRoster::admit(Pass& pass, const TunerDevice& device)
{
    if (entries_.size() < most) {
        entries_.push_back(Entry{device, true, 0});
        pass.claimed.push_back(true);
        return entries_.size() - 1;
    }
    std::optional<std::size_t> slot;
    for (std::size_t at = 0; at < entries_.size(); ++at) {
        if (pass.claimed[at] || entries_[at].present) { continue; }
        if (!slot || entries_[at].gone_at < entries_[*slot].gone_at) { slot = at; }
    }
    if (slot) {
        entries_[*slot] = Entry{device, true, 0};
        pass.claimed[*slot] = true;
    }
    return slot;
}

std::vector<DeviceRoster::Update> DeviceRoster::merge(std::span<const TunerDevice> listed)
{
    const std::scoped_lock lock(mutex_);
    Pass pass;
    pass.claimed.assign(entries_.size(), false);
    pass.placed.resize(listed.size());
    keep(pass, listed);
    retire(pass);
    for (const std::size_t position : pass.unplaced) {
        pass.placed[position] = admit(pass, listed[position]);
        if (pass.placed[position]) { pass.additions.push_back({Change::added, *pass.placed[position]}); }
    }
    placed_ = std::move(pass.placed);
    std::ranges::sort(pass.additions, {}, &Update::ordinal);
    pass.removals.insert(pass.removals.end(), pass.additions.begin(), pass.additions.end());
    return std::move(pass.removals);
}

std::optional<std::size_t> DeviceRoster::ordinal_of(std::size_t position) const
{
    const std::scoped_lock lock(mutex_);
    return position < placed_.size() ? placed_[position] : std::nullopt;
}

std::vector<DeviceRoster::Entry> DeviceRoster::entries() const
{
    const std::scoped_lock lock(mutex_);
    return entries_;
}

} // namespace qvn::application
