#pragma once

#include <atomic>
#include <chrono>
#include <concepts>
#include <condition_variable>
#include <cstddef>
#include <expected>
#include <memory>
#include <mutex>
#include <optional>
#include <string_view>
#include <stdexcept>
#include <type_traits>
#include <vector>

#include "domain/frequency.hpp"
#include "application/multiplex_key.hpp"
#include "application/requester.hpp"
#include "domain/plp.hpp"
#include "domain/contract.hpp"

namespace qvn::application {

/// @brief Names why a multiplex could not be leased.
enum class LeaseError {
    /// @brief Every tuner is locked elsewhere and none may be taken.
    tuner_busy,
};

/// @brief Gets the stable code of a lease refusal.
/// @param error The refusal.
/// @return A lowercase, dot-separated code.
[[nodiscard]] constexpr std::string_view code_of(LeaseError error) noexcept
{
    switch (error) {
    case LeaseError::tuner_busy:
        return "tuner.busy";
    }
    return "tuner.unknown";
}

/// @brief Marks a lease taken to watch; a recording may take its tuner.
struct ViewerClaim {
    /// @brief What the lease is taken for.
    static constexpr Requester requester = Requester::viewer;
};

/// @brief Marks a lease taken to record; it is never taken away.
struct RecordingClaim {
    /// @brief What the lease is taken for.
    static constexpr Requester requester = Requester::recording;
};

/// @brief Records one holder's share of a tuner.
struct TunerShare {
    /// @brief The zero-based index of the tuner.
    std::size_t tuner;
    /// @brief Whether the tuner was taken away: from a viewer or a scan for a recording, from a guide refresh for a viewer or a recording.
    std::atomic<bool> revoked{false};
};

/// @brief Marks a lease taken to scan: a whole tuner with no multiplex; a recording may take it.
struct ScanClaim {
    /// @brief What the lease is taken for.
    static constexpr Requester requester = Requester::scan;
};

/// @brief Marks a lease taken to refresh the guide: a whole tuner; a viewer or a recording may take it.
struct RefreshClaim {
    /// @brief What the lease is taken for.
    static constexpr Requester requester = Requester::refresh;
};

class MultiplexSharing;

/// @brief Names the claims that share a tuner by multiplex: a viewer and a recording.
template <typename Claim>
concept SharedClaim = std::same_as<Claim, ViewerClaim> || std::same_as<Claim, RecordingClaim>;

/// @brief Marks a lease taken to probe the signal: a whole tuner; any other holder takes it, and it is the first one taken from.
struct ProbeClaim {
    /// @brief What the lease is taken for.
    static constexpr Requester requester = Requester::probe;
};

/// @brief Names the claims that hold a whole tuner and are released with their revocation observed.
template <typename Claim>
concept WholeTunerClaim = std::same_as<Claim, ScanClaim> || std::same_as<Claim, RefreshClaim> || std::same_as<Claim, ProbeClaim>;

/// @brief Names the claims a lease may be taken for, each of which says what it is taken for.
template <typename Claim>
concept LeaseClaim = (SharedClaim<Claim> || WholeTunerClaim<Claim>) && std::same_as<std::remove_const_t<decltype(Claim::requester)>, Requester>;

/// @brief Holds one share of a tuner; the sharing instance must outlive its leases.
/// @tparam Claim The purpose the share was taken for.
template <LeaseClaim Claim>
class Lease final {
public:
    /// @brief Takes the share of another lease, which is left released.
    /// @param other The lease to take it from.
    Lease(Lease&& other) noexcept : share_(std::move(other.share_)), owner_(other.owner_) {}

    /// @brief Releases the share held and takes the one of another lease.
    /// @param other The lease to take it from.
    /// @return This lease.
    Lease& operator=(Lease&& other) noexcept
    {
        if (this != &other) {
            release();
            share_ = std::move(other.share_);
            owner_ = other.owner_;
        }
        return *this;
    }
    Lease(const Lease&) = delete;
    Lease& operator=(const Lease&) = delete;

    /// @brief Gives the share back.
    ~Lease() { release(); }

    /// @brief Gets the tuner the share is on.
    /// @return The zero-based index of the tuner.
    /// @details Precondition: the lease was neither moved nor released.
    [[nodiscard]] std::size_t tuner() const
    {
        QVN_EXPECTS(share_ != nullptr);
        return share_->tuner;
    }

    /// @brief Determines whether the tuner was taken away from this lease for another holder.
    /// @return True if revoked, moved or released; otherwise false.
    [[nodiscard]] bool revoked() const noexcept { return !share_ || share_->revoked.load(); }

private:
    friend class MultiplexSharing;

    /// @brief Holds a share that was taken.
    /// @param owner The sharing that gave it.
    /// @param share The share.
    Lease(MultiplexSharing& owner, std::shared_ptr<TunerShare> share) noexcept : share_(std::move(share)), owner_(&owner) {}

    /// @brief Gives the share back, once.
    void release() noexcept;

    /// @brief The share; null once the lease was moved or released.
    std::shared_ptr<TunerShare> share_;
    /// @brief The sharing that gave it.
    MultiplexSharing* owner_;
};

/// @brief Shares the tuners of a machine: one lock per multiplex; a recording takes a tuner from a viewer or a scan, and a viewer or
/// a recording takes one from a guide refresh.
class MultiplexSharing final {
public:
    /// @brief Makes the sharing of a number of tuners.
    /// @param tuners The number of tuners; zero leases nothing.
    /// @param scan_release_wait How long a recording waits for a revoked scan to close.
    MultiplexSharing(std::size_t tuners, std::chrono::milliseconds scan_release_wait);

    /// @brief Leases a share of a tuner locked, or to be locked, to a multiplex.
    /// @details When every tuner is held, a viewer may take one from a guide refresh and a recording from a refresh or a scan: the holder
    /// is revoked and the call waits at most `scan_release_wait` for it to close.
    /// @tparam Claim The purpose of the lease.
    /// @param multiplex The multiplex to read.
    /// @return The lease, or `LeaseError::tuner_busy` when no tuner is free or may be taken.
    template <SharedClaim Claim>
    [[nodiscard]] std::expected<Lease<Claim>, LeaseError> lease(const MultiplexKey& multiplex)
    {
        return wrapped<Claim>(take(multiplex, Claim::requester));
    }

    /// @brief Determines whether a viewer or recording is the last holder of its tuner.
    /// @tparam Claim The viewer or recording claim.
    /// @param lease The active lease.
    /// @return True when an active lease of this sharing would free its tuner.
    template <SharedClaim Claim>
    [[nodiscard]] bool last(const Lease<Claim>& lease) const
    {
        return lease.owner_ == this && lease.share_ && last_holder(lease.share_);
    }

    /// @brief Releases a scan lease and observes any revocation before release.
    /// @param lease The scan reservation of this sharing.
    /// @return True when the scan was revoked; otherwise false.
    [[nodiscard]] bool release_scan(Lease<ScanClaim>& lease) noexcept;

    /// @brief Releases a guide refresh lease and observes any revocation before release.
    /// @param lease The refresh reservation of this sharing.
    /// @return True when the refresh was revoked; otherwise false.
    [[nodiscard]] bool release_refresh(Lease<RefreshClaim>& lease) noexcept;

    /// @brief Releases a probe lease and observes any revocation before release.
    /// @param lease The probe reservation of this sharing.
    /// @return True when the probe was revoked; otherwise false.
    [[nodiscard]] bool release_probe(Lease<ProbeClaim>& lease) noexcept;

    /// @brief What holds one tuner, read at one instant.
    struct SlotView {
        /// @brief The multiplex the tuner is locked to, or nothing while it is free or reserved whole.
        std::optional<MultiplexKey> multiplex;
        /// @brief The viewers that share the tuner.
        std::size_t viewers = 0;
        /// @brief The recordings that hold the tuner.
        std::size_t recordings = 0;
        /// @brief What the whole-tuner reservation is for, or nothing when none holds the tuner.
        std::optional<Requester> reservation;
        /// @brief Whether the reservation was asked to let go and a taker waits for it to close.
        bool closing = false;
    };

    /// @brief Reads what holds each tuner.
    /// @return One view for each tuner, in index order.
    [[nodiscard]] std::vector<SlotView> view() const;

    /// @brief Gets the multiplex a tuner is locked to.
    /// @param tuner The zero-based index of the tuner.
    /// @return The multiplex, or none while the tuner is free.
    [[nodiscard]] std::optional<MultiplexKey> locked_to(std::size_t tuner) const;

    /// @brief Takes a tuner nobody holds, for a scan that tunes it as it likes.
    /// @return The lease, or `LeaseError::tuner_busy` when every tuner is held.
    [[nodiscard]] std::expected<Lease<ScanClaim>, LeaseError> reserve()
    {
        return wrapped<ScanClaim>(take_whole(ScanClaim::requester));
    }

    /// @brief Takes a tuner nobody holds, to read the guide of the carriers one after another.
    /// @details A viewer or a recording takes the tuner from the refresh: its share is revoked and the taker waits
    /// for it to close, as a recording waits for a scan.
    /// @return The lease, or `LeaseError::tuner_busy` when every tuner is held.
    [[nodiscard]] std::expected<Lease<RefreshClaim>, LeaseError> reserve_for_refresh()
    {
        return wrapped<RefreshClaim>(take_whole(RefreshClaim::requester));
    }

    /// @brief Takes a tuner nobody holds, to probe the signal on.
    /// @details Any viewer, recording, scan or refresh takes the tuner from the probe: its share is revoked and the taker waits for it
    /// to close. The probe takes nothing from anyone.
    /// @return The lease, or `LeaseError::tuner_busy` when every tuner is held.
    [[nodiscard]] std::expected<Lease<ProbeClaim>, LeaseError> reserve_for_probe()
    {
        return wrapped<ProbeClaim>(take_whole(ProbeClaim::requester));
    }

private:
    template <LeaseClaim Claim>
    friend class Lease;

    /// @brief One holder of a tuner: its share and what it holds the tuner for.
    struct Holder {
        /// @brief The share the holder keeps.
        std::shared_ptr<TunerShare> share;
        /// @brief What the share was taken for.
        Requester requester;
    };

    /// @brief The state of one tuner.
    struct Slot {
        /// @brief The multiplex the tuner is locked to, or nothing while it is free or reserved whole.
        std::optional<MultiplexKey> multiplex;
        /// @brief The shares that hold the tuner.
        std::vector<Holder> holders;
        /// @brief What the whole-tuner reservation is for, or nothing when none holds the tuner.
        std::optional<Requester> reservation;
        /// @brief Whether the reservation was asked to let go and the slot waits for it to close.
        bool handoff = false;
    };

    /// @brief Names whom taking a slot takes it from.
    enum class Preemption {
        /// @brief Nobody: the slot is free or already holds the multiplex.
        none,
        /// @brief The viewers of the slot, which a recording may take it from.
        viewers,
        /// @brief The whole-tuner reservation of a scan or a refresh, which is asked to let go.
        reservation,
    };

    /// @brief The slot chosen for a multiplex, and whom it is taken from; the end of the slots when there is none.
    struct Choice {
        /// @brief The slot.
        std::vector<Slot>::iterator slot;
        /// @brief Whom it is taken from.
        Preemption preemption = Preemption::none;
    };

    /// @brief Chooses the slot a multiplex is taken in: its own, a free one, a refresh's, a viewers' one, a scan's.
    /// @param multiplex The multiplex to read.
    /// @param requester What the share is taken for.
    /// @return The slot and whom it is taken from.
    [[nodiscard]] Choice choose_slot(const MultiplexKey& multiplex, Requester requester);

    /// @brief Asks the holder of a reservation to let go and waits for it, with the slot marked as handed off.
    /// @param lock The lock of the sharing, held, which the wait releases.
    /// @param slot The slot whose reservation is asked.
    /// @return `true` when the reservation was given up in time.
    [[nodiscard]] bool wait_for_reservation(std::unique_lock<std::mutex>& lock, Slot& slot);

    /// @brief Takes a share of a tuner for a multiplex, taking the tuner from another holder when the requester may.
    /// @details Taking a tuner from a scan or a refresh waits at most `scan_release_wait` for it to close.
    /// @param multiplex The multiplex to read.
    /// @param requester What the share is taken for.
    /// @return The share, or `LeaseError::tuner_busy` when no tuner is free or may be taken, or the holder did not let go in time.
    std::expected<std::shared_ptr<TunerShare>, LeaseError> take(const MultiplexKey& multiplex, Requester requester);

    /// @brief Makes the lease of a share that was taken, or passes the refusal on.
    /// @tparam Claim What the lease is for.
    /// @param share The share or the refusal of the take.
    /// @return The lease, or the refusal.
    template <LeaseClaim Claim>
    [[nodiscard]] std::expected<Lease<Claim>, LeaseError> wrapped(std::expected<std::shared_ptr<TunerShare>, LeaseError> share)
    {
        if (!share) { return std::unexpected(share.error()); }
        return Lease<Claim>(*this, std::move(*share));
    }

    /// @brief Takes a whole tuner that nobody holds.
    /// @param purpose What the reservation is for.
    /// @return The share, or `LeaseError::tuner_busy` when every tuner is held.
    std::expected<std::shared_ptr<TunerShare>, LeaseError> take_whole(Requester purpose);

    /// @brief Releases a whole-tuner lease and tells whether the tuner was taken away from it before.
    /// @tparam Claim The scan or refresh claim.
    /// @param lease The lease; one of another sharing or already released is left alone.
    /// @return True when the share was revoked; otherwise false.
    template <WholeTunerClaim Claim>
    [[nodiscard]] bool release_observing_revocation(Lease<Claim>& lease) noexcept
    {
        if (lease.owner_ != this || !lease.share_) {
            return false;
        }
        const auto share = lease.share_;
        lease.release();
        return share->revoked.load();
    }

    /// @brief Determines whether a share is the only holder of its tuner.
    /// @param share The share.
    /// @return True when the share is the one holder.
    [[nodiscard]] bool last_holder(const std::shared_ptr<TunerShare>& share) const;

    /// @brief Gives a share back, and frees the tuner when it was the last holder.
    /// @param share The share.
    void release(const TunerShare& share) noexcept;

    /// @brief Guards the slots.
    mutable std::mutex mutex_;
    /// @brief Signalled when a tuner is left with no holder.
    std::condition_variable released_;
    /// @brief The state of each tuner.
    std::vector<Slot> slots_;
    /// @brief The longest a taker waits for a revoked scan or refresh to close.
    std::chrono::milliseconds scan_release_wait_;
};

template <LeaseClaim Claim>
void Lease<Claim>::release() noexcept
{
    if (share_) {
        owner_->release(*share_);
        share_.reset();
    }
}

} // namespace qvn::application
