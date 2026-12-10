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

/// @brief Names the claims that hold a whole tuner and are released with their revocation observed.
template <typename Claim>
concept WholeTunerClaim = std::same_as<Claim, ScanClaim> || std::same_as<Claim, RefreshClaim>;

/// @brief Names the claims a lease may be taken for, each of which says what it is taken for.
template <typename Claim>
concept LeaseClaim = (SharedClaim<Claim> || WholeTunerClaim<Claim>) && std::same_as<std::remove_const_t<decltype(Claim::requester)>, Requester>;

/// @brief Holds one share of a tuner; the sharing instance must outlive its leases.
/// @tparam Claim The purpose the share was taken for.
template <LeaseClaim Claim>
class Lease final {
public:
    Lease(Lease&& other) noexcept : share_(std::move(other.share_)), owner_(other.owner_) {}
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
    ~Lease() { release(); }

    /// @brief Gets the tuner the share is on.
    /// @return The zero-based index of the tuner.
    /// @exception std::logic_error The lease was moved or released.
    [[nodiscard]] std::size_t tuner() const
    {
        if (!share_) { throw std::logic_error("Lease has no tuner"); }
        return share_->tuner;
    }

    /// @brief Determines whether the tuner was taken away from this lease for another holder.
    /// @return True if revoked, moved or released; otherwise false.
    [[nodiscard]] bool revoked() const noexcept { return !share_ || share_->revoked.load(); }

private:
    friend class MultiplexSharing;

    Lease(MultiplexSharing& owner, std::shared_ptr<TunerShare> share) noexcept : share_(std::move(share)), owner_(&owner) {}

    void release() noexcept;

    std::shared_ptr<TunerShare> share_;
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
    /// @tparam Claim The purpose of the lease.
    /// @param multiplex The multiplex to read.
    /// @return The lease, or `LeaseError::tuner_busy` when no tuner is free or may be taken.
    template <SharedClaim Claim>
    [[nodiscard]] std::expected<Lease<Claim>, LeaseError> lease(const MultiplexKey& multiplex)
    {
        auto share = take(multiplex, Claim::requester);
        if (!share) {
            return std::unexpected(share.error());
        }
        return Lease<Claim>(*this, std::move(*share));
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

    /// @brief Gets the multiplex a tuner is locked to.
    /// @param tuner The zero-based index of the tuner.
    /// @return The multiplex, or none while the tuner is free.
    [[nodiscard]] std::optional<MultiplexKey> locked_to(std::size_t tuner) const;

    /// @brief Takes a tuner nobody holds, for a scan that tunes it as it likes.
    /// @return The lease, or `LeaseError::tuner_busy` when every tuner is held.
    [[nodiscard]] std::expected<Lease<ScanClaim>, LeaseError> reserve()
    {
        auto share = take_whole(ScanClaim::requester);
        if (!share) {
            return std::unexpected(share.error());
        }
        return Lease<ScanClaim>(*this, std::move(*share));
    }

    /// @brief Takes a tuner nobody holds, to read the guide of the carriers one after another.
    /// @details A viewer or a recording takes the tuner from the refresh: its share is revoked and the taker waits
    /// for it to close, as a recording waits for a scan.
    /// @return The lease, or `LeaseError::tuner_busy` when every tuner is held.
    [[nodiscard]] std::expected<Lease<RefreshClaim>, LeaseError> reserve_for_refresh()
    {
        auto share = take_whole(RefreshClaim::requester);
        if (!share) {
            return std::unexpected(share.error());
        }
        return Lease<RefreshClaim>(*this, std::move(*share));
    }

private:
    template <LeaseClaim Claim>
    friend class Lease;

    struct Holder {
        std::shared_ptr<TunerShare> share;
        Requester requester;
    };

    struct Slot {
        std::optional<MultiplexKey> multiplex;
        std::vector<Holder> holders;
        std::optional<Requester> reservation;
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
        std::vector<Slot>::iterator slot;
        Preemption preemption = Preemption::none;
    };

    /// @brief Chooses the slot a multiplex is taken in: its own, a free one, a refresh's, a viewers' one, a scan's.
    [[nodiscard]] Choice choose_slot(const MultiplexKey& multiplex, Requester requester);

    /// @brief Asks the holder of a reservation to let go and waits for it, with the slot marked as handed off.
    /// @return `true` when the reservation was given up in time.
    [[nodiscard]] bool wait_for_reservation(std::unique_lock<std::mutex>& lock, Slot& slot);

    std::expected<std::shared_ptr<TunerShare>, LeaseError> take(const MultiplexKey& multiplex, Requester requester);
    std::expected<std::shared_ptr<TunerShare>, LeaseError> take_whole(Requester purpose);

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

    [[nodiscard]] bool last_holder(const std::shared_ptr<TunerShare>& share) const;
    void release(const TunerShare& share) noexcept;

    mutable std::mutex mutex_;
    std::condition_variable released_;
    std::vector<Slot> slots_;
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
