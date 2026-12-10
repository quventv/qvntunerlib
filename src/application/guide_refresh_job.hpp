#pragma once

#include <chrono>
#include <cstddef>
#include <expected>
#include <memory>
#include <mutex>
#include <stop_token>
#include <thread>
#include <vector>

#include "application/diagnostics.hpp"
#include "application/guide_refresh.hpp"
#include "application/guide_store.hpp"
#include "application/reception.hpp"
#include "application/steady_clock.hpp"

namespace qvn::application {

/// @brief Visits each carrier of the line-up in turn and lets its event tables fill the guide.
/// @details A refresh takes a tuner only while one is free, gives it up when the lease says it is wanted, and never
/// waits on a viewer or a recording. A carrier that does not lock, or whose reception faults, is given up and the refresh
/// goes on; the end of the refresh says how many were.
class GuideRefreshJob final : public GuideRefreshControl {
public:
    /// @brief Sets how long a refresh waits for each thing.
    struct Timing {
        /// @brief How long each carrier is read.
        std::chrono::milliseconds dwell{20'000};
        /// @brief How long a carrier waits for a free tuner before it is given up.
        std::chrono::milliseconds patience{30'000};
        /// @brief How often a wait looks at the lease and at the clock; a lease is revoked by a flag the sharing sets
        /// without calling out, so a wait polls. A request to stop wakes a wait at once, whatever this is.
        std::chrono::milliseconds poll{100};
    };

    /// @brief Makes a refresh with the default waits.
    /// @param carriers The carriers to visit; it outlives the job.
    /// @param tuners The tuners to take; it outlives the job.
    /// @param reception Makes the streams that read a carrier; it outlives the job and fills the store.
    /// @param store The guide the streams fill; it outlives the job.
    /// @param diagnostics Takes the lines of the refresh; it outlives the job.
    /// @param clock Measures the dwell and the patience; it outlives the job.
    GuideRefreshJob(const CarrierSource& carriers, GuideTunerSource& tuners, ReceptionFactory& reception, const GuideStore& store,
        Diagnostics& diagnostics, const SteadyClock& clock);

    /// @brief Makes a refresh with waits of its own.
    /// @param carriers The carriers to visit; it outlives the job.
    /// @param tuners The tuners to take; it outlives the job.
    /// @param reception Makes the streams that read a carrier; it outlives the job and fills the store.
    /// @param store The guide the streams fill; it outlives the job.
    /// @param diagnostics Takes the lines of the refresh; it outlives the job.
    /// @param clock Measures the dwell and the patience; it outlives the job.
    /// @param timing The waits; the poll is longer than zero.
    /// @pre `timing.poll` is longer than zero.
    GuideRefreshJob(const CarrierSource& carriers, GuideTunerSource& tuners, ReceptionFactory& reception, const GuideStore& store,
        Diagnostics& diagnostics, const SteadyClock& clock, Timing timing);

    /// @brief Stops a running refresh and waits for it.
    ~GuideRefreshJob() override;

    GuideRefreshJob(const GuideRefreshJob&) = delete;
    GuideRefreshJob& operator=(const GuideRefreshJob&) = delete;

    /// @inheritdoc
    [[nodiscard]] std::expected<void, GuideRefreshStartError> start() override;

    /// @inheritdoc
    void request_stop() noexcept override;

    /// @inheritdoc
    [[nodiscard]] GuideRefreshStatus status() const override;

private:
    /// @brief Names how a carrier ended.
    enum class Visit {
        /// @brief The tables were read for the whole dwell.
        read,
        /// @brief No tuner came free in time, or the tuner was taken away while the carrier was read.
        skipped,
        /// @brief The carrier did not lock.
        unlocked,
        /// @brief The reception of the carrier faulted.
        faulted,
        /// @brief The request to stop came first; the carrier counts as neither read nor given up.
        stopped,
    };

    /// @brief Names why no tuner was taken for a carrier.
    enum class NoTuner {
        /// @brief The request to stop came first.
        stopped,
        /// @brief Every tuner was held until the patience ran out.
        patience,
    };

    /// @brief Names how a wait ended.
    enum class Waited { elapsed, stopped, revoked };

    /// @brief Counts the carriers given up, by cause; guarded by the mutex.
    struct GivenUp {
        /// @brief The carriers that did not lock.
        std::size_t unlocked = 0;
        /// @brief The carriers whose reception faulted.
        std::size_t faulted = 0;
    };

    void run(std::stop_token stop, std::vector<std::shared_ptr<const domain::Multiplex>> carriers);
    [[nodiscard]] Visit visit(std::stop_token stop, const domain::Multiplex& carrier);
    [[nodiscard]] std::expected<std::unique_ptr<GuideTunerLease>, NoTuner> reserved(std::stop_token stop);
    [[nodiscard]] Visit read(std::stop_token stop, const domain::Multiplex& carrier, const GuideTunerLease& lease);
    [[nodiscard]] Waited wait(std::stop_token stop, std::chrono::milliseconds time, const GuideTunerLease* lease) const;
    void count(Visit how);
    void finish(GuideRefreshOutcome outcome);
    void summarize(GuideRefreshOutcome outcome);

    const CarrierSource& carriers_;
    GuideTunerSource& tuners_;
    ReceptionFactory& reception_;
    const GuideStore& store_;
    Diagnostics& diagnostics_;
    const SteadyClock& clock_;
    Timing timing_;
    mutable std::mutex mutex_;
    GuideRefreshStatus status_;
    GivenUp given_up_;
    // Last member: destroyed and joined before the rest.
    std::jthread worker_;
};

    /// @brief Names how a wait ended.
    enum class Waited { elapsed, stopped, revoked };

    void run(std::stop_token stop, std::vector<std::shared_ptr<const domain::Multiplex>> carriers);
    [[nodiscard]] Visit visit(std::stop_token stop, const domain::Multiplex& carrier);
    [[nodiscard]] std::unique_ptr<GuideTunerLease> reserved(std::stop_token stop);
    [[nodiscard]] Visit read(std::stop_token stop, const domain::Multiplex& carrier, const GuideTunerLease& lease);
    [[nodiscard]] Waited wait(std::stop_token stop, std::chrono::milliseconds time, const GuideTunerLease* lease) const;
    void count(Visit how);
    void finish(GuideRefreshOutcome outcome);
    void summarize(GuideRefreshOutcome outcome);

    const CarrierSource& carriers_;
    GuideTunerSource& tuners_;
    ReceptionFactory& reception_;
    const GuideStore& store_;
    Diagnostics& diagnostics_;
    Timing timing_;
    mutable std::mutex mutex_;
    GuideRefreshStatus status_;
    // Counted by the worker alone, from the start of a refresh to its end.
    std::size_t lock_failures_ = 0;
    std::size_t faults_ = 0;
    // Last member: destroyed and joined before the rest.
    std::jthread worker_;
};

} // namespace qvn::application
