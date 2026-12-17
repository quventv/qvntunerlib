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
        /// without calling out, so a wait polls. A request to stop wakes a wait at once, whatever this is, and a clock moved
        /// by hand wakes it when it moves.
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
    enum class Waited {
        /// @brief The whole time passed.
        elapsed,
        /// @brief The request to stop came first.
        stopped,
        /// @brief The lease was revoked first.
        revoked,
    };

    /// @brief Counts the carriers given up, by cause; guarded by the mutex.
    struct GivenUp {
        /// @brief The carriers that did not lock.
        std::size_t unlocked = 0;
        /// @brief The carriers whose reception faulted.
        std::size_t faulted = 0;
    };

    /// @brief Visits each carrier in order, then writes the summary and publishes the end.
    /// @param stop Ends the refresh.
    /// @param carriers The carriers to read.
    void run(const std::stop_token& stop, const std::vector<std::shared_ptr<const domain::Multiplex>>& carriers);

    /// @brief Takes a tuner for a carrier and reads the carrier on it.
    /// @param stop Ends the visit.
    /// @param carrier The carrier to read.
    /// @return How the visit ended.
    [[nodiscard]] Visit visit(const std::stop_token& stop, const domain::Multiplex& carrier);

    /// @brief Asks for a tuner until one is given, the patience is spent or a stop comes.
    /// @param stop Ends the wait.
    /// @return The lease, or why none was given.
    [[nodiscard]] std::expected<std::unique_ptr<GuideTunerLease>, NoTuner> reserved(const std::stop_token& stop);

    /// @brief Tunes the carrier, waits for the dwell and stops the reception.
    /// @param stop Ends the dwell.
    /// @param carrier The carrier to read.
    /// @param lease The tuner of the reception.
    /// @return How the reading ended.
    [[nodiscard]] Visit read(const std::stop_token& stop, const domain::Multiplex& carrier, const GuideTunerLease& lease);

    /// @brief Waits on the clock of the job.
    /// @param stop Ends the wait.
    /// @param time The longest wait.
    /// @param lease The lease whose revocation ends the wait; none for a wait that has no tuner.
    /// @return How the wait ended.
    [[nodiscard]] Waited wait(const std::stop_token& stop, std::chrono::milliseconds time, const GuideTunerLease* lease) const;

    /// @brief Adds a visit to the counts of the status.
    /// @param how How the visit ended.
    void count(Visit how);

    /// @brief Publishes the end of the refresh.
    /// @param outcome The outcome to publish.
    void finish(GuideRefreshOutcome outcome);

    /// @brief Writes the summary of the refresh to the diagnostics.
    /// @param outcome The outcome to write.
    void summarize(GuideRefreshOutcome outcome);

    const CarrierSource& carriers_;
    GuideTunerSource& tuners_;
    ReceptionFactory& reception_;
    const GuideStore& store_;
    Diagnostics& diagnostics_;
    const SteadyClock& clock_;
    Timing timing_;
    /// @brief Guards the status and the counts of the carriers given up.
    mutable std::mutex mutex_;
    GuideRefreshStatus status_;
    GivenUp given_up_;
    /// @brief The thread of the running refresh; the last member, so that it is joined before the rest is destroyed.
    std::jthread worker_;
};

} // namespace qvn::application
