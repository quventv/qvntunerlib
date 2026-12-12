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
    return release_observing_revocation(lease);
}

bool MultiplexSharing::release_refresh(Lease<RefreshClaim>& lease) noexcept
{
    return release_observing_revocation(lease);
}

bool MultiplexSharing::release_probe(Lease<ProbeClaim>& lease) noexcept
{
    return release_observing_revocation(lease);
}

std::vector<MultiplexSharing::SlotView> MultiplexSharing::view() const
{
    const std::scoped_lock lock(mutex_);
    std::vector<SlotView> views;
    views.reserve(slots_.size());
    for (const Slot& slot : slots_) {
        const auto count = [&slot](Requester requester) {
            return static_cast<std::size_t>(std::ranges::count_if(slot.holders, [requester](const Holder& holder) { return holder.requester == requester; }));
        };
        views.push_back(SlotView{slot.multiplex, count(Requester::viewer), count(Requester::recording), slot.reservation, slot.handoff});
    }
    return views;
}

std::optional<MultiplexKey> MultiplexSharing::locked_to(std::size_t tuner) const
{
    const std::scoped_lock lock(mutex_);
    return tuner < slots_.size() ? slots_[tuner].multiplex : std::nullopt;
}

MultiplexSharing::Choice MultiplexSharing::choose_slot(const MultiplexKey& multiplex, Requester requester)
{
    const auto free = [](const Slot& candidate) { return !candidate.multiplex && !candidate.reservation && !candidate.handoff; };
    const auto reserved_for = [this](Requester holder) {
        return std::ranges::find_if(slots_, [holder](const Slot& candidate) { return candidate.reservation == holder && !candidate.handoff; });
    };
    auto slot = std::ranges::find_if(slots_, [&](const Slot& candidate) { return candidate.multiplex == multiplex && !candidate.handoff; });
    if (slot == slots_.end()) { slot = std::ranges::find_if(slots_, free); }
    if (slot != slots_.end()) { return {slot, Preemption::none}; }
    slot = reserved_for(Requester::probe);
    if (slot != slots_.end()) { return {slot, Preemption::reservation}; }
    slot = reserved_for(Requester::refresh);
    if (slot != slots_.end()) { return {slot, Preemption::reservation}; }
    if (requester != Requester::recording) { return {slots_.end(), Preemption::none}; }
    slot = std::ranges::find_if(slots_, [](const Slot& candidate) {
        return !candidate.reservation && !candidate.handoff &&
            std::ranges::none_of(candidate.holders, [](const Holder& holder) { return holder.requester == Requester::recording; });
    });
    if (slot != slots_.end()) { return {slot, Preemption::viewers}; }
    slot = reserved_for(Requester::scan);
    return {slot, slot != slots_.end() ? Preemption::reservation : Preemption::none};
}

bool MultiplexSharing::wait_for_reservation(std::unique_lock<std::mutex>& lock, Slot& slot)
{
    // Made first, so a failure changes nothing.
    std::vector<std::shared_ptr<TunerShare>> asked;
    asked.reserve(slot.holders.size());
    slot.handoff = true;
    for (const auto& holder : slot.holders) {
        if (!holder.share->revoked.exchange(true)) { asked.push_back(holder.share); }
    }
    bool closed = false;
    try { closed = released_.wait_for(lock, scan_release_wait_, [&] { return !slot.reservation; }); }
    catch (...) {
        slot.handoff = false;
        for (const auto& share : asked) { share->revoked.store(false); }
        throw;
    }
    slot.handoff = false;
    // The taker gave up, so the holder keeps its tuner.
    if (!closed) {
        for (const auto& share : asked) { share->revoked.store(false); }
    }
    return closed;
}

std::expected<std::shared_ptr<TunerShare>, LeaseError> MultiplexSharing::take(const MultiplexKey& multiplex, Requester requester)
{
    std::unique_lock lock(mutex_);
    const auto [slot, preemption] = choose_slot(multiplex, requester);
    if (slot == slots_.end()) { return std::unexpected(LeaseError::tuner_busy); }

    auto share = std::make_shared<TunerShare>(static_cast<std::size_t>(slot - slots_.begin()));
    if (preemption == Preemption::reservation) {
        if (!wait_for_reservation(lock, *slot)) { return std::unexpected(LeaseError::tuner_busy); }
    }
    // Insertion may allocate: the holders are replaced in one step.
    if (preemption == Preemption::viewers) {
        std::vector<Holder> replacing;
        replacing.push_back(Holder{share, requester});
        for (const auto& holder : slot->holders) { holder.share->revoked.store(true); }
        slot->holders.swap(replacing);
    } else {
        slot->holders.push_back(Holder{share, requester});
    }
    slot->multiplex = multiplex;
    slot->reservation.reset();
    return share;
}

std::expected<std::shared_ptr<TunerShare>, LeaseError> MultiplexSharing::take_whole(Requester purpose)
{
    std::unique_lock lock(mutex_);
    auto slot = std::ranges::find_if(slots_, [](const Slot& candidate) {
        return !candidate.multiplex && !candidate.reservation && !candidate.handoff;
    });
    if (slot == slots_.end() && purpose != Requester::probe) {
        // A probe yields to scans and refreshes, as to viewers.
        slot = std::ranges::find_if(slots_, [](const Slot& candidate) { return candidate.reservation == Requester::probe && !candidate.handoff; });
        if (slot != slots_.end() && !wait_for_reservation(lock, *slot)) { return std::unexpected(LeaseError::tuner_busy); }
    }
    if (slot == slots_.end()) {
        return std::unexpected(LeaseError::tuner_busy);
    }
    auto share = std::make_shared<TunerShare>(static_cast<std::size_t>(slot - slots_.begin()));
    slot->holders.push_back(Holder{share, purpose});
    slot->reservation = purpose;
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
        slot.reservation.reset();
        released_.notify_all();
    }
}

} // namespace qvn::application
