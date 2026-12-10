#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <stop_token>
#include <string_view>
#include <thread>

#include "application/guide_refresh.hpp"
#include "application/guide_store.hpp"
#include "application/reception.hpp"
#include "application/telemetry.hpp"

namespace qvn::application {

/// @brief Visits each carrier of the line-up in turn and lets its event tables fill the guide.
/// @details A refresh takes a tuner only while one is free, gives it up when the lease says it is wanted, and never
/// waits on a viewer or a recording.
class GuideRefreshJob final : public GuideRefreshControl {
public:
    /// @brief Sets how long a refresh waits for each thing.
    struct Timing {
        /// @brief How long each carrier is read.
        std::chrono::milliseconds dwell{20'000};
        /// @brief How long a carrier waits for a free tuner before it is given up.
        std::chrono::milliseconds patience{30'000};
        /// @brief How often a wait looks at the lease and the stop request.
        std::chrono::milliseconds poll{100};
    };

    /// @brief Makes a refresh.
    /// @param carriers The carriers to visit; it outlives the job.
    /// @param tuners The tuners to take; it outlives the job.
    /// @param reception Makes the streams that read a carrier; it outlives the job and fills the store.
    /// @param store The guide the streams fill; it outlives the job.
    /// @param telemetry The receiver of faults; it outlives the job.
    /// @details The waits are the ones `Timing` holds by default.
    GuideRefreshJob(const CarrierSource& carriers, GuideTunerSource& tuners, ReceptionFactory& reception, const GuideStore& store,
        Telemetry& telemetry);

    /// @brief Makes a refresh with waits of its own.
    /// @param carriers The carriers to visit; it outlives the job.
    /// @param tuners The tuners to take; it outlives the job.
    /// @param reception Makes the streams that read a carrier; it outlives the job and fills the store.
    /// @param store The guide the streams fill; it outlives the job.
    /// @param telemetry The receiver of faults; it outlives the job.
    /// @param timing The waits.
    GuideRefreshJob(const CarrierSource& carriers, GuideTunerSource& tuners, ReceptionFactory& reception, const GuideStore& store,
        Telemetry& telemetry, Timing timing);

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
    enum class Visit { read, skipped };
    enum class Waited { elapsed, stopped, revoked };

    void run(std::stop_token stop, std::vector<std::shared_ptr<const domain::Multiplex>> carriers);
    [[nodiscard]] Visit visit(std::stop_token stop, const domain::Multiplex& carrier);
    [[nodiscard]] Waited wait(std::stop_token stop, std::chrono::milliseconds time, const GuideTunerLease* lease);
    void count(Visit visit);
    void report(TelemetryLevel level, std::string_view site, std::string_view message) noexcept;
    void finish(GuideRefreshOutcome outcome);

    const CarrierSource& carriers_;
    GuideTunerSource& tuners_;
    ReceptionFactory& reception_;
    const GuideStore& store_;
    Telemetry& telemetry_;
    Timing timing_;
    mutable std::mutex mutex_;
    std::condition_variable_any wake_;
    GuideRefreshStatus status_;
    std::atomic_flag tune_reported_{};
    // Last member: it is destroyed and joined first, before what the thread uses.
    std::jthread worker_;
};

} // namespace qvn::application
