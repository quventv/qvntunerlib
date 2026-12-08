#include "application/multiplex_sharing.hpp"

#include <algorithm>

namespace qvn::application {

MultiplexSharing::MultiplexSharing(std::size_t tuners, std::chrono::milliseconds scan_release_wait)
    : slots_(tuners), scan_release_wait_(scan_release_wait) {}

bool MultiplexSharing::last_holder(const std::shared_ptr<TunerShare>& share) const
{
    const std::scoped_lock lock(mutex_);
    const auto& slot = slots_[share->tuner];
    return slot.holders.size() == 1 && slot.holders.front().share == share;
}

bool MultiplexSharing::release_scan(Lease<ScanClaim>& lease) noexcept
{
    if (lease.owner_ != this || !lease.share_) {
        return false;
    }
    const auto share = lease.share_;
    lease.release();
    return share->revoked.load();
}

std::optional<MultiplexKey> MultiplexSharing::locked_to(std::size_t tuner) const
{
    const std::scoped_lock lock(mutex_);
    return tuner < slots_.size() ? slots_[tuner].multiplex : std::nullopt;
}

std::expected<std::shared_ptr<TunerShare>, LeaseError> MultiplexSharing::take(const MultiplexKey& multiplex, bool recording)
{
    std::unique_lock lock(mutex_);
    const auto free = [](const Slot& candidate) { return !candidate.multiplex && !candidate.reserved && !candidate.handoff; };
    auto slot = std::ranges::find_if(slots_, [&](const Slot& candidate) { return candidate.multiplex == multiplex && !candidate.handoff; });
    if (slot == slots_.end()) { slot = std::ranges::find_if(slots_, free); }
    bool preempt_viewers = false;
    bool preempt_scan = false;
    if (slot == slots_.end() && recording) {
        slot = std::ranges::find_if(slots_, [](const Slot& candidate) {
            return !candidate.reserved && !candidate.handoff &&
                std::ranges::none_of(candidate.holders, [](const Holder& holder) { return holder.recording; });
        });
        preempt_viewers = slot != slots_.end();
        if (!preempt_viewers) {
            slot = std::ranges::find_if(slots_, [](const Slot& candidate) { return candidate.reserved && !candidate.handoff; });
            preempt_scan = slot != slots_.end();
        }
    }
    if (slot == slots_.end()) { return std::unexpected(LeaseError::tuner_busy); }

    auto share = std::make_shared<TunerShare>(static_cast<std::size_t>(slot - slots_.begin()));
    if (preempt_scan) {
        slot->handoff = true;
        for (const auto& holder : slot->holders) { holder.share->revoked.store(true); }
        bool closed;
        try { closed = released_.wait_for(lock, scan_release_wait_, [&] { return !slot->reserved; }); }
        catch (...) { slot->handoff = false; throw; }
        slot->handoff = false;
        if (!closed) { return std::unexpected(LeaseError::tuner_busy); }
    } else if (preempt_viewers) {
        for (const auto& holder : slot->holders) { holder.share->revoked.store(true); }
        slot->holders.clear();
    }
    // The holder insertion may allocate; publish the new slot only after it succeeds.
    slot->holders.push_back(Holder{share, recording});
    slot->multiplex = multiplex;
    slot->reserved = false;
    return share;
}

std::expected<std::shared_ptr<TunerShare>, LeaseError> MultiplexSharing::take_whole()
{
    const std::scoped_lock lock(mutex_);
    const auto slot = std::ranges::find_if(slots_, [](const Slot& candidate) {
        return !candidate.multiplex && !candidate.reserved && !candidate.handoff;
    });
    if (slot == slots_.end()) {
        return std::unexpected(LeaseError::tuner_busy);
    }
    auto share = std::make_shared<TunerShare>(static_cast<std::size_t>(slot - slots_.begin()));
    slot->holders.push_back(Holder{share, false});
    slot->reserved = true;
    return share;
}

void MultiplexSharing::release(const TunerShare& share) noexcept
{
    const std::scoped_lock lock(mutex_);
    Slot& slot = slots_[share.tuner];
    const auto removed = std::ranges::remove_if(slot.holders, [&share](const Holder& holder) { return holder.share.get() == &share; });
    if (removed.empty()) {
        return;
    }
    slot.holders.erase(removed.begin(), removed.end());
    if (slot.holders.empty()) {
        slot.multiplex.reset();
        slot.reserved = false;
        released_.notify_all();
    }
}

} // namespace qvn::application
