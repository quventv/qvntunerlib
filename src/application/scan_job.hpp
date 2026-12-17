#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

#include "application/lineup.hpp"
#include "application/lineup_persistence.hpp"
#include "application/multiplex_sharing.hpp"
#include "application/scan_control.hpp"
#include "application/scan_log.hpp"
#include "application/scan_use_case.hpp"
#include "application/signal_board.hpp"
#include "application/telemetry.hpp"

namespace qvn::application {

/// @brief Converts a durable generation refusal to the scan-start contract.
/// @param error The storage or counter refusal.
/// @return The named scan-start refusal.
[[nodiscard]] constexpr ScanStartError scan_start_error(ScanGenerationError error) noexcept
{
    switch (error) {
    case ScanGenerationError::exhausted: return ScanStartError::generation_exhausted;
    case ScanGenerationError::storage_refused: return ScanStartError::persistence_refused;
    }
    return ScanStartError::persistence_refused;
}

/// @brief Scans carrier groups on a separate thread and retains a checkpoint when interrupted.
class ScanJob final : public ScanControl, public ScanPlanControl {
public:
    /// @brief Makes the tuner on the scanning thread; it is destroyed there.
    using TunerFactory = std::function<std::unique_ptr<Tuner>(std::size_t tuner)>;
    /// @brief Supplies monotonic time for checkpoint validity.
    using Clock = std::function<std::chrono::steady_clock::time_point()>;
    /// @brief The maximum age of an interrupted scan that can be resumed.
    static constexpr auto checkpoint_lifetime = std::chrono::minutes(15);
    /// @brief Most distinct service names in a progress preview.
    static constexpr std::size_t max_preview_names = 12;
    /// @brief Maximum UTF-8 bytes retained per preview name.
    static constexpr std::size_t max_preview_name_bytes = 128;

    /// @brief Makes a scan of explicit carriers, each as a group of one.
    /// @param scan The scan use case.
    /// @param sharing The tuner reservation.
    /// @param lineup The last complete line-up.
    /// @param signals The tuner signal board shared with reception.
    /// @param persistence The snapshot and generation store.
    /// @param telemetry The receiver of refusals and scan faults.
    /// @param carriers The explicit carriers.
    /// @param tuners The tuner factory.
    /// @param clock The monotonic checkpoint clock.
    /// @param initial_refusal The refused initial scan, if any.
    ScanJob(const ScanUseCase& scan, MultiplexSharing& sharing, Lineup& lineup, SignalBoard& signals, LineupPersistence& persistence,
        Telemetry& telemetry, std::vector<std::shared_ptr<const domain::Multiplex>> carriers, TunerFactory tuners, Clock clock = std::chrono::steady_clock::now, std::optional<ScanStartError> initial_refusal = std::nullopt);

    /// @brief Initializes the grouped scan job; the application roles outlive the job.
    /// @param scan The scan use case.
    /// @param sharing The tuner reservation.
    /// @param lineup The last complete lineup.
    /// @param signals The tuner signal board shared with reception.
    /// @param persistence The storage of complete scan snapshots.
    /// @param telemetry The receiver of storage refusals and scan faults.
    /// @param groups The ordered carrier alternatives.
    /// @param tuners The tuner factory.
    /// @param clock The monotonic clock used to expire stale checkpoints.
    /// @param initial_refusal A refused standalone initial scan, if any.
    ScanJob(const ScanUseCase& scan, MultiplexSharing& sharing, Lineup& lineup, SignalBoard& signals, LineupPersistence& persistence,
        Telemetry& telemetry, std::vector<CarrierAlternatives> groups, TunerFactory tuners, Clock clock = std::chrono::steady_clock::now, std::optional<ScanStartError> initial_refusal = std::nullopt);

    /// @brief Stops a running scan and joins its thread.
    ~ScanJob() override = default;

    /// @brief Gives the job a port to write how each scan starts and ends.
    /// @details Called before the first scan is started.
    /// @param diagnostics The port; it outlives the job.
    void log_to(Diagnostics& diagnostics) noexcept { log_.use(diagnostics); }

    /// @brief Starts a new scan, or resumes the next pending group on interruption.
    /// @details The start holds the state lock while the generation of the scan is stored, so a call of `status` or `request_stop` made
    /// meanwhile waits for that write; no call waits for a tuner.
    /// @return Nothing once the scan is under way, or why it was not started.
    [[nodiscard]] std::expected<void, ScanStartError> start() override;

    /// @inheritdoc
    [[nodiscard]] std::expected<void, ScanStartError> start(std::shared_ptr<const CarrierPlan> plan, ScanSource source) override;

    using ScanPlanControl::start;

    /// @inheritdoc
    void request_stop() noexcept override;

    /// @brief Gets a snapshot of the scan state without waiting for its tuner.
    /// @details A start that is storing its generation holds the state lock, and this call waits for that write.
    /// @return The state as it stands.
    [[nodiscard]] ScanStatus status() const override;

private:
    /// @brief Starts a scan, or resumes an interrupted one when no plan is chosen.
    /// @param chosen The groups of a chosen plan, or none for the configured ones.
    /// @param source What the request named.
    /// @return Nothing once the scan is under way, or why it was not started.
    [[nodiscard]] std::expected<void, ScanStartError> begin(std::optional<std::vector<CarrierAlternatives>> chosen, ScanSource source);

    /// @brief Names whether a start begins a scan or resumes the interrupted one.
    enum class StartKind {
        /// @brief A scan from the first group.
        fresh,
        /// @brief The scan that was interrupted, from the group it stopped at.
        continued,
    };

    /// @brief Names whether the checkpoint a scan left can be resumed from.
    enum class Checkpoint {
        /// @brief The reception ended in a way that leaves the checkpoint true.
        valid,
        /// @brief The reception failed, so what the checkpoint holds cannot be relied on.
        invalid,
    };

    /// @brief Holds the scan state a start replaces, to put it back when the start fails.
    struct Previous {
        /// @brief The groups the last scan asked.
        std::vector<CarrierAlternatives> groups;
        /// @brief The group count before discovery.
        std::size_t base_groups;
        /// @brief The retained checkpoint.
        ScanCheckpoint checkpoint;
        /// @brief The published status.
        ScanStatus status;
    };

    /// @brief Notes why a start was refused and answers with it.
    /// @param error The reason.
    /// @return The refusal, ready to be returned; the published status holds it too.
    [[nodiscard]] std::unexpected<ScanStartError> refuse(ScanStartError error);

    /// @brief Reserves the next generation with the line-up as it stands.
    /// @return The generation, or the reason it could not be reserved; the status holds the generation either way.
    [[nodiscard]] std::expected<std::uint64_t, ScanStartError> reserve_generation();

    /// @brief Tells whether the interrupted scan of a moment ago may be resumed at the instant given.
    /// @param now The instant.
    /// @return True when the scan was interrupted and not longer ago than `checkpoint_lifetime`.
    [[nodiscard]] bool checkpoint_is_fresh(std::chrono::steady_clock::time_point now) const;

    /// @brief Chooses the groups of the scan about to start, and keeps what it replaces.
    /// @param chosen The groups of a chosen plan, or none for the configured ones.
    /// @param previous Receives the state replaced, as soon as it is replaced, so that a failure can put it back.
    /// @return `StartKind::continued` when the interrupted scan is resumed and nothing was replaced, `StartKind::fresh` otherwise.
    [[nodiscard]] StartKind select_plan(std::optional<std::vector<CarrierAlternatives>> chosen, std::optional<Previous>& previous);

    /// @brief Makes the status of the scan about to run.
    /// @param kind Whether the scan resumes the interrupted one.
    /// @param generation The generation reserved for it.
    /// @param source What the request named.
    /// @return The status.
    [[nodiscard]] ScanStatus status_of_start(StartKind kind, std::uint64_t generation, ScanSource source) const;

    /// @brief Publishes the new status and starts the thread that scans.
    /// @param lease The tuner reserved for the scan.
    /// @param generation The generation reserved for it.
    /// @param next The status to publish.
    void launch(Lease<ScanClaim> lease, std::uint64_t generation, ScanStatus next);

    /// @brief Puts back what a failed start replaced and refuses the start; called inside a handler only.
    /// @param lock The lock of the start, released before the failure is reported.
    /// @param previous The state replaced, if any.
    /// @param generation The generation reserved for the scan.
    /// @return The refusal `ScanStartError::worker_unavailable`.
    [[nodiscard]] std::expected<void, ScanStartError> abandon_start(std::unique_lock<std::mutex>& lock, std::optional<Previous>& previous,
        std::uint64_t generation);

    /// @brief Runs the scan on its thread: receives the groups, gives the tuner back, commits the line-up and publishes the outcome.
    /// @param stop Asks the scan to end at the next group.
    /// @param lease The tuner reserved for the scan; it is given back before the outcome is published.
    /// @param publication Publishes the signal of the tuner while the scan holds it.
    void run(const std::stop_token& stop, Lease<ScanClaim> lease, SignalBoard::ScanPublication publication);

    /// @brief Receives the groups of the scan; a failure is reported and read from the answer.
    /// @param stop Asks the scan to end at the next group.
    /// @param lease The tuner reserved for the scan.
    /// @param publication Publishes the signal of the tuner while the scan holds it.
    /// @param report Receives what the scan found.
    /// @return `Checkpoint::invalid` when the reception failed, which leaves the checkpoint unusable.
    [[nodiscard]] Checkpoint receive(const std::stop_token& stop, const Lease<ScanClaim>& lease, SignalBoard::ScanPublication& publication,
        ScanReport& report);

    /// @brief Gives the tuner back and reports what the reception left unsaid.
    /// @param lease The tuner reserved for the scan.
    /// @param report What the scan found; it is marked interrupted when the reservation was revoked.
    void end_reception(Lease<ScanClaim>& lease, ScanReport& report);

    /// @brief Assembles and keeps the line-up when the scan ran to its end.
    /// @param stop Tells whether a stop was asked before the commit began.
    /// @param report What the scan found.
    /// @return How the scan ended.
    [[nodiscard]] ScanOutcome commit(const std::stop_token& stop, ScanReport& report);

    /// @brief Reads the instant an interrupted scan may be resumed from.
    /// @param outcome How the scan ended.
    /// @param checkpoint Whether the checkpoint the scan left can be relied on.
    /// @return The instant, or nothing when the scan did not end interrupted with a usable checkpoint.
    [[nodiscard]] std::optional<std::chrono::steady_clock::time_point> interruption_instant(ScanOutcome outcome, Checkpoint checkpoint);

    /// @brief Lists the carriers of the groups with the count of channels each gave, none until it was asked.
    /// @param groups The groups of the scan.
    /// @return One entry for each group, in order.
    [[nodiscard]] std::vector<ScanBandEntry> make_band(std::span<const CarrierAlternatives> groups) const;

    /// @brief Publishes the progress of the scan to the status.
    /// @param step The groups asked and the services found so far.
    /// @exception std::logic_error The step breaks the order of the band.
    void publish_progress(const ScanProgress& step);

    /// @brief Gives a condition of the scan to the telemetry; a receiver that fails is ignored.
    /// @param level How much the condition matters.
    /// @param site The constant that names where the condition arose.
    /// @param message The text.
    void report_condition(TelemetryLevel level, std::string_view site, std::string_view message) noexcept;

    /// @brief Gives a fault of the scan to the telemetry with the cause of the exception being handled; call it inside a handler only.
    /// @param site The constant that names where the fault arose.
    /// @param what What the scan was doing.
    void report_failure(std::string_view site, std::string_view what) noexcept;

    /// @brief Words how each scan starts and ends.
    ScanLog log_;
    /// @brief The scan use case that visits the groups.
    const ScanUseCase& scan_;
    /// @brief Reserves the tuner of the scan and gives it back.
    MultiplexSharing& sharing_;
    /// @brief Holds the line-up a complete scan replaces.
    Lineup& lineup_;
    /// @brief Publishes the signal of the tuner of the scan.
    SignalBoard& signals_;
    /// @brief Stores the line-up and the generation of the scan.
    LineupPersistence& persistence_;
    /// @brief Receives the refusals and faults of the scan.
    Telemetry& telemetry_;
    /// @brief The groups of the plan the job was made with.
    const std::vector<CarrierAlternatives> configured_groups_;
    /// @brief The group count before discovery, of the configured or chosen plan.
    std::size_t base_groups_;
    /// @brief The groups the scan asks, the discovered ones included.
    std::vector<CarrierAlternatives> groups_;
    /// @brief What an interrupted scan keeps to resume from.
    ScanCheckpoint checkpoint_;
    /// @brief Makes the tuner on the scanning thread.
    TunerFactory tuners_;
    /// @brief Gives the instant a checkpoint is dated from.
    Clock clock_;
    /// @brief The instant the last scan was interrupted, or nothing when it cannot be resumed.
    std::optional<std::chrono::steady_clock::time_point> interrupted_at_;
    /// @brief Guards the state of the job; `start` holds it while the generation is stored.
    mutable std::mutex mutex_;
    /// @brief The status `status` gives.
    ScanStatus status_;
    /// @brief Whether the scan has begun to commit its line-up, after which a stop has no effect.
    bool committing_ = false;
    /// @brief The thread of the scan; it is the last member, so that it is joined before anything it reads is destroyed.
    std::jthread scanning_;
};

} // namespace qvn::application
