#include "application/scan_job.hpp"

#include <algorithm>
#include <format>
#include <stdexcept>
#include <utility>

#include "application/handled_exception.hpp"
#include "application/lineup_assembler.hpp"
#include "application/scan_signal_observer.hpp"
#include "application/utf8_prefix.hpp"
#include "domain/contract.hpp"

namespace qvn::application {
namespace {

/// @brief Makes a group of one candidate of each carrier.
/// @param carriers The carriers, in the order they are asked.
/// @return The groups, in the same order.
std::vector<CarrierAlternatives> singleton_groups(std::vector<std::shared_ptr<const domain::Multiplex>> carriers)
{
    std::vector<CarrierAlternatives> groups;
    groups.reserve(carriers.size());
    for (auto& carrier : carriers) { groups.emplace_back(std::move(carrier)); }
    return groups;
}

/// @brief Fences scan observations by the active generation and tuner lease.
class GenerationSignalObserver final : public ScanSignalObserver {
public:
    /// @brief Makes an observer that publishes while the scan holds the tuner.
    /// @param publication Where the readings go; it outlives the observer.
    /// @param lease The tuner of the scan; it outlives the observer.
    /// @param stop Ends the scan.
    GenerationSignalObserver(SignalBoard::ScanPublication& publication, const Lease<ScanClaim>& lease, std::stop_token stop)
        : publication_(publication), lease_(lease), stop_(std::move(stop)) {}

    /// @inheritdoc
    void observed(const domain::Multiplex&, const SignalReading& reading) noexcept override
    {
        if (!stop_.stop_requested() && !lease_.revoked()) {
            publication_.publish(reading);
        }
    }

private:
    /// @brief Where the readings go.
    SignalBoard::ScanPublication& publication_;
    /// @brief The tuner of the scan, whose revocation ends the publication.
    const Lease<ScanClaim>& lease_;
    /// @brief Ends the scan.
    std::stop_token stop_;
};

} // namespace

ScanJob::ScanJob(const ScanUseCase& scan, MultiplexSharing& sharing, Lineup& lineup, SignalBoard& signals, LineupPersistence& persistence,
    Telemetry& telemetry, std::vector<std::shared_ptr<const domain::Multiplex>> carriers, TunerFactory tuners, Clock clock, std::optional<ScanStartError> initial_refusal)
    : ScanJob(scan, sharing, lineup, signals, persistence, telemetry, singleton_groups(std::move(carriers)), std::move(tuners), std::move(clock), initial_refusal) {}

ScanJob::ScanJob(const ScanUseCase& scan, MultiplexSharing& sharing, Lineup& lineup, SignalBoard& signals, LineupPersistence& persistence,
    Telemetry& telemetry, std::vector<CarrierAlternatives> groups, TunerFactory tuners, Clock clock, std::optional<ScanStartError> initial_refusal)
    : scan_(scan), sharing_(sharing), lineup_(lineup), signals_(signals), persistence_(persistence), telemetry_(telemetry),
      configured_groups_(std::move(groups)), base_groups_(configured_groups_.size()), tuners_(std::move(tuners)), clock_(std::move(clock))
{
    status_.band = make_band(configured_groups_);
    status_.total = status_.band.size();
    status_.generation = persistence_.generation();
    status_.start_refusal = initial_refusal;
}

std::vector<ScanBandEntry> ScanJob::make_band(std::span<const CarrierAlternatives> groups) const
{
    std::vector<ScanBandEntry> result;
    result.reserve(groups.size());
    for (const auto& group : groups) { result.push_back({group.candidates().front()->frequency(), std::nullopt}); }
    return result;
}

std::expected<void, ScanStartError> ScanJob::start()
{
    return begin(std::nullopt, ScanSource{ScanOrigin::configured_plan, {}});
}

std::expected<void, ScanStartError> ScanJob::start(std::shared_ptr<const CarrierPlan> plan, ScanSource source)
{
    QVN_EXPECTS(plan != nullptr);
    auto groups = plan->groups();
    QVN_EXPECTS(!groups.empty());
    return begin(std::move(groups), std::move(source));
}

std::unexpected<ScanStartError> ScanJob::refuse(ScanStartError error)
{
    status_.start_refusal = error;
    log_.refused(error);
    return std::unexpected(error);
}

std::expected<std::uint64_t, ScanStartError> ScanJob::reserve_generation()
{
    const auto generation = persistence_.begin_scan(lineup_.snapshot());
    if (!generation) {
        status_.generation = persistence_.generation();
        return std::unexpected(scan_start_error(generation.error()));
    }
    status_.generation = *generation;
    return *generation;
}

bool ScanJob::checkpoint_is_fresh(std::chrono::steady_clock::time_point now) const
{
    return interrupted_at_ && now >= *interrupted_at_ &&
        (*interrupted_at_ > std::chrono::steady_clock::time_point::max() - checkpoint_lifetime || now <= *interrupted_at_ + checkpoint_lifetime);
}

ScanJob::StartKind ScanJob::select_plan(std::optional<std::vector<CarrierAlternatives>> chosen, std::optional<Previous>& previous)
{
    const auto now = clock_();
    const bool continuing = !chosen && checkpoint_is_fresh(now) && status_.outcome == ScanOutcome::interrupted && checkpoint_.next_group <= groups_.size();
    if (continuing) { return StartKind::continued; }
    previous.emplace(std::move(groups_), base_groups_, std::move(checkpoint_), status_);
    if (chosen) { groups_ = std::move(*chosen); } else { groups_ = configured_groups_; }
    base_groups_ = groups_.size();
    checkpoint_ = {};
    return StartKind::fresh;
}

ScanStatus ScanJob::status_of_start(StartKind kind, std::uint64_t generation, ScanSource source) const
{
    const bool continuing = kind == StartKind::continued;
    return ScanStatus{
        .running = true,
        .asked = checkpoint_.next_group,
        .total = groups_.size(),
        .services = checkpoint_.found.size(),
        .outcome = status_.outcome,
        .resumed_from = continuing ? std::optional(checkpoint_.next_group) : std::nullopt,
        .issues = checkpoint_.reported_issues(),
        .band = continuing ? status_.band : make_band(groups_),
        .preview = continuing ? status_.preview : std::vector<std::string>{},
        .generation = generation,
        .start_refusal = std::nullopt,
        .source = continuing ? status_.source : std::move(source),
    };
}

void ScanJob::launch(Lease<ScanClaim> lease, std::uint64_t generation, ScanStatus next)
{
    auto publication = signals_.begin_scan(lease.tuner(), generation);
    status_ = std::move(next);
    committing_ = false;
    log_.started(status_, lease.tuner());
    scanning_ = std::jthread([this](std::stop_token stop, Lease<ScanClaim> held, SignalBoard::ScanPublication signal) {
        run(stop, std::move(held), std::move(signal));
    }, std::move(lease), std::move(publication));
}

std::expected<void, ScanStartError> ScanJob::abandon_start(std::unique_lock<std::mutex>& lock, std::optional<Previous>& previous, std::uint64_t generation)
{
    if (previous) {
        groups_ = std::move(previous->groups);
        base_groups_ = previous->base_groups;
        checkpoint_ = std::move(previous->checkpoint);
        status_ = std::move(previous->status);
        status_.generation = generation;
    }
    status_.running = false;
    status_.outcome = ScanOutcome::interrupted;
    interrupted_at_.reset();
    const auto failure = refuse(ScanStartError::worker_unavailable);
    lock.unlock();
    report_failure("scan.worker", "Scan could not start");
    return failure;
}

std::expected<void, ScanStartError> ScanJob::begin(std::optional<std::vector<CarrierAlternatives>> chosen, ScanSource source)
{
    std::unique_lock lock(mutex_);
    if (status_.running) { return refuse(ScanStartError::already_running); }
    auto lease = sharing_.reserve();
    if (!lease) { return refuse(ScanStartError::tuner_busy); }
    const auto generation = reserve_generation();
    if (!generation) { return refuse(generation.error()); }
    std::optional<Previous> previous;
    try {
        const auto kind = select_plan(std::move(chosen), previous);
        auto next = status_of_start(kind, *generation, std::move(source));
        launch(std::move(*lease), *generation, std::move(next));
    } catch (...) {
        return abandon_start(lock, previous, *generation);
    }
    return {};
}

void ScanJob::request_stop() noexcept
{
    const std::scoped_lock lock(mutex_);
    if (status_.running && !committing_) { scanning_.request_stop(); }
}

void ScanJob::publish_progress(const ScanProgress& step)
{
    const std::scoped_lock lock(mutex_);
    if (groups_.size() < base_groups_ || groups_.size() - base_groups_ > ScanUseCase::max_discovered_groups
        || step.total != groups_.size() || step.asked < status_.asked || step.asked > status_.asked + 1
        || step.asked > step.total || step.services < status_.services || step.services > checkpoint_.found.size()
        || (step.asked == status_.asked && step.services != status_.services)) {
        throw std::logic_error("Scan progress violates the ordered band contract");
    }
    while (status_.band.size() < groups_.size()) {
        status_.band.push_back({groups_[status_.band.size()].candidates().front()->frequency(), std::nullopt});
    }
    if (step.asked > status_.asked) {
        status_.band[step.asked - 1].channels = step.services - status_.services;
    }
    for (std::size_t at = status_.services; at < step.services && status_.preview.size() < max_preview_names; ++at) {
        const auto& name = checkpoint_.found[at].name;
        const auto bounded = Utf8Prefix(name, max_preview_name_bytes).view();
        if (!bounded.empty() && std::ranges::find(status_.preview, bounded) == status_.preview.end()) {
            status_.preview.emplace_back(bounded);
        }
    }
    status_.asked = step.asked;
    status_.total = status_.band.size();
    status_.services = step.services;
    status_.issues = checkpoint_.reported_issues();
}

ScanStatus ScanJob::status() const
{
    const std::scoped_lock lock(mutex_);
    return status_;
}

void ScanJob::report_condition(TelemetryLevel level, std::string_view site, std::string_view message) noexcept
{
    try { telemetry_.report(level, site, message); }
    catch (...) { /* A failed diagnostic receiver cannot stop scan cleanup. */ }
}

void ScanJob::report_failure(std::string_view site, std::string_view what) noexcept
{
    try { report_condition(TelemetryLevel::error, site, std::format("{}: {}", what, HandledException().text())); }
    catch (...) { report_condition(TelemetryLevel::error, site, what); }
}

ScanJob::Checkpoint ScanJob::receive(const std::stop_token& stop, const Lease<ScanClaim>& lease, SignalBoard::ScanPublication& publication, ScanReport& report)
{
    GenerationSignalObserver observer(publication, lease, stop);
    try {
        const std::unique_ptr<Tuner> tuner = tuners_(lease.tuner());
        if (!tuner) {
            report.interrupted = true;
            report_condition(TelemetryLevel::error, "scan.receive", "Scan reception failed: Missing tuner");
            return Checkpoint::invalid;
        }
        report = scan_.scan_groups(*tuner, groups_, checkpoint_, [this](const ScanProgress& step) { publish_progress(step); },
            [&stop, &lease] { return stop.stop_requested() || lease.revoked(); }, &observer);
        report.interrupted = report.interrupted || stop.stop_requested() || lease.revoked();
        return Checkpoint::valid;
    } catch (...) {
        report.interrupted = true;
        report_failure("scan.receive", "Scan reception failed");
        return Checkpoint::invalid;
    }
}

void ScanJob::end_reception(Lease<ScanClaim>& lease, ScanReport& report)
{
    // Close the tuner before releasing its reservation.
    const bool revoked = sharing_.release_scan(lease);
    report.interrupted = report.interrupted || revoked;
    if (report.discarded != 0) {
        report_condition(TelemetryLevel::error, "scan.carrier", "Numbered service had no carrier");
    }
    if (report.discovery_truncated) {
        report_condition(TelemetryLevel::warning, "scan.discovery", "Discovered carrier limit reached");
    }
}

ScanOutcome ScanJob::commit(const std::stop_token& stop, ScanReport& report)
{
    {
        const std::scoped_lock lock(mutex_);
        report.interrupted = report.interrupted || stop.stop_requested();
        committing_ = !report.interrupted;
    }
    if (report.interrupted) { return ScanOutcome::interrupted; }
    try {
        auto channels = LineupAssembler().assemble(report, checkpoint_.locked_carriers);
        if (channels.empty()) { return ScanOutcome::nothing_found; }
        if (const auto saved = persistence_.save(channels); !saved) {
            report_condition(TelemetryLevel::warning, "scan.persistence", saved.error());
            log_.not_saved(channels.size());
        }
        lineup_.replace(std::move(channels));
        return ScanOutcome::completed;
    } catch (...) {
        report_failure("scan.complete", "Scan completion failed");
        return ScanOutcome::interrupted;
    }
}

std::optional<std::chrono::steady_clock::time_point> ScanJob::interruption_instant(ScanOutcome outcome, Checkpoint checkpoint)
{
    if (outcome != ScanOutcome::interrupted || checkpoint == Checkpoint::invalid) { return std::nullopt; }
    try { return clock_(); }
    catch (...) {
        report_failure("scan.clock", "Scan checkpoint clock failed");
        return std::nullopt;
    }
}

void ScanJob::run(const std::stop_token& stop, Lease<ScanClaim> lease, SignalBoard::ScanPublication publication)
{
    ScanReport report;
    const auto checkpoint = receive(stop, lease, publication, report);
    publication.close();
    end_reception(lease, report);
    const ScanOutcome outcome = commit(stop, report);
    log_.ended(status(), report, outcome, checkpoint == Checkpoint::valid);
    const auto interrupted = interruption_instant(outcome, checkpoint);
    const std::scoped_lock lock(mutex_);
    interrupted_at_ = interrupted;
    status_.running = false;
    status_.outcome = outcome;
    committing_ = false;
}

} // namespace qvn::application
