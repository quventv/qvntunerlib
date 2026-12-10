#pragma once

#include <chrono>
#include <cstddef>
#include <memory>
#include <mutex>
#include <stop_token>
#include <thread>
#include <vector>

#include "application/diagnostics.hpp"
#include "application/guide_refresh.hpp"
#include "application/guide_store.hpp"
#include "application/reception.hpp"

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
        /// @brief How often a wait looks at the lease and at the request to stop; a lease is revoked by a flag the
        /// sharing sets without calling out, so a wait polls.
        std::chrono::milliseconds poll{100};
    };

    /// @brief Makes a refresh with the default waits.
    /// @param carriers The carriers to visit; it outlives the job.
    /// @param tuners The tuners to take; it outlives the job.
    /// @param reception Makes the streams that read a carrier; it outlives the job and fills the store.
    /// @param store The guide the streams fill; it outlives the job.
    /// @param diagnostics Takes the lines of the refresh; it outlives the job.
    GuideRefreshJob(const CarrierSource& carriers, GuideTunerSource& tuners, ReceptionFactory& reception, const GuideStore& store,
        Diagnostics& diagnostics);

    /// @brief Makes a refresh with waits of its own.
    /// @param carriers The carriers to visit; it outlives the job.
    /// @param tuners The tuners to take; it outlives the job.
    /// @param reception Makes the streams that read a carrier; it outlives the job and fills the store.
    /// @param store The guide the streams fill; it outlives the job.
    /// @param diagnostics Takes the lines of the refresh; it outlives the job.
    /// @param timing The waits.
    GuideRefreshJob(const CarrierSource& carriers, GuideTunerSource& tuners, ReceptionFactory& reception, const GuideStore& store,
        Diagnostics& diagnostics, Timing timing);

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
        /// @brief No tuner came free, the carrier did not lock, its reception faulted or the tuner was taken away.
        skipped,
        /// @brief The request to stop came first; the carrier counts as neither read nor skipped.
        stopped,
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
