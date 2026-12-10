#include "application/scan_job.hpp"

#include <algorithm>
#include <format>
#include <stdexcept>
#include <utility>

#include "application/handled_exception.hpp"
#include "application/lineup_assembler.hpp"
#include "application/scan_signal_observer.hpp"

namespace qvn::application {
namespace {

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
    GenerationSignalObserver(SignalBoard::ScanPublication& publication, const Lease<ScanClaim>& lease, std::stop_token stop)
        : publication_(publication), lease_(lease), stop_(std::move(stop)) {}

    void observed(const domain::Multiplex&, const SignalReading& reading) noexcept override
    {
        if (!stop_.stop_requested() && !lease_.revoked()) {
            publication_.publish(reading);
        }
    }

private:
    SignalBoard::ScanPublication& publication_;
    const Lease<ScanClaim>& lease_;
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
    return begin(std::nullopt);
}

std::expected<void, ScanStartError> ScanJob::start(std::shared_ptr<const CarrierPlan> plan)
{
    if (!plan) { throw std::invalid_argument("Scan plan is null"); }
    auto groups = plan->groups();
    if (groups.empty()) { throw std::invalid_argument("Scan plan has no carrier group"); }
    return begin(std::move(groups));
}

std::expected<void, ScanStartError> ScanJob::begin(std::optional<std::vector<CarrierAlternatives>> chosen)
{
    std::unique_lock lock(mutex_);
    const auto refuse = [this](ScanStartError error) {
        status_.start_refusal = error;
        return std::unexpected(error);
    };
    if (status_.running) { return refuse(ScanStartError::already_running); }
    auto lease = sharing_.reserve();
    if (!lease) { return refuse(ScanStartError::tuner_busy); }
    const auto complete = lineup_.snapshot();
    const auto generation = persistence_.begin_scan(complete);
    if (!generation) {
        status_.generation = persistence_.generation();
        return refuse(scan_start_error(generation.error()));
    }
    status_.generation = *generation;
    std::optional<Previous> previous;
    try {
        const auto now = clock_();
        const bool fresh_checkpoint = interrupted_at_ && now >= *interrupted_at_ &&
            (*interrupted_at_ > std::chrono::steady_clock::time_point::max() - checkpoint_lifetime ||
                now <= *interrupted_at_ + checkpoint_lifetime);
        const bool continuing = !chosen && fresh_checkpoint && status_.outcome == ScanOutcome::interrupted && checkpoint_.next_group <= groups_.size();
        if (!continuing) {
            previous.emplace(std::move(groups_), base_groups_, std::move(checkpoint_), status_);
            groups_ = chosen ? std::move(*chosen) : configured_groups_;
            base_groups_ = groups_.size();
            checkpoint_ = {};
        }
        auto band = continuing ? status_.band : make_band(groups_);
        auto preview = continuing ? status_.preview : std::vector<std::string>{};
        ScanStatus next{
            .running = true,
            .asked = checkpoint_.next_group,
            .total = groups_.size(),
            .services = checkpoint_.found.size(),
            .outcome = status_.outcome,
            .resumed_from = continuing ? std::optional(checkpoint_.next_group) : std::nullopt,
            .issues = checkpoint_.reported_issues(),
            .band = std::move(band),
            .preview = std::move(preview),
            .generation = *generation,
            .start_refusal = std::nullopt,
        };
        auto publication = signals_.begin_scan(lease->tuner(), *generation);
        status_ = std::move(next);
        committing_ = false;
        scanning_ = std::jthread([this](std::stop_token stop, Lease<ScanClaim> held, SignalBoard::ScanPublication signal) {
            run(std::move(stop), std::move(held), std::move(signal));
        }, std::move(*lease), std::move(publication));
    } catch (...) {
        // Restores the previous scan state when the worker cannot start.
        if (previous) {
            groups_ = std::move(previous->groups);
            base_groups_ = previous->base_groups;
            checkpoint_ = std::move(previous->checkpoint);
            status_ = std::move(previous->status);
            status_.generation = *generation;
        }
        status_.running = false;
        status_.outcome = ScanOutcome::interrupted;
        interrupted_at_.reset();
        const auto failure = refuse(ScanStartError::worker_unavailable);
        lock.unlock();
        report_failure("scan.worker", "Scan could not start");
        return failure;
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
        std::size_t length = std::min(name.size(), max_preview_name_bytes);
        if (length < name.size()) {
            while (length != 0 && (static_cast<unsigned char>(name[length]) & 0xc0u) == 0x80u) { --length; }
        }
        const auto bounded = name.substr(0, length);
        if (!bounded.empty() && std::ranges::find(status_.preview, bounded) == status_.preview.end()) {
            status_.preview.push_back(bounded);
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

void ScanJob::run(std::stop_token stop, Lease<ScanClaim> lease, SignalBoard::ScanPublication publication)
{
    ScanReport report;
    bool checkpoint_valid = true;
    GenerationSignalObserver observer(publication, lease, stop);
    try {
        const std::unique_ptr<Tuner> tuner = tuners_(lease.tuner());
        if (!tuner) { throw std::runtime_error("Missing tuner"); }
        report = scan_.scan_groups(*tuner, groups_, checkpoint_, [this](const ScanProgress& step) { publish_progress(step); },
            [&stop, &lease] { return stop.stop_requested() || lease.revoked(); }, &observer);
        report.interrupted = report.interrupted || stop.stop_requested() || lease.revoked();
    } catch (...) {
        checkpoint_valid = false;
        report.interrupted = true;
        report_failure("scan.receive", "Scan reception failed");
    }
    publication.close();
    // Close the tuner before releasing its reservation.
    const bool revoked = sharing_.release_scan(lease);
    report.interrupted = report.interrupted || revoked;
    if (report.discarded != 0) {
        report_condition(TelemetryLevel::error, "scan.carrier", "Numbered service had no carrier");
    }
    if (report.discovery_truncated) {
        report_condition(TelemetryLevel::warning, "scan.discovery", "Discovered carrier limit reached");
    }

    ScanOutcome outcome = ScanOutcome::interrupted;
    {
        const std::scoped_lock lock(mutex_);
        report.interrupted = report.interrupted || stop.stop_requested();
        committing_ = !report.interrupted;
    }
    try {
        if (!report.interrupted) {
            auto channels = LineupAssembler().assemble(report, checkpoint_.locked_carriers);
            if (!channels.empty()) {
                if (const auto saved = persistence_.save(channels); !saved) {
                    report_condition(TelemetryLevel::warning, "scan.persistence", saved.error());
                }
                lineup_.replace(std::move(channels));
                outcome = ScanOutcome::completed;
            } else {
                outcome = ScanOutcome::nothing_found;
            }
        }
    } catch (...) {
        report_failure("scan.complete", "Scan completion failed");
    }
    std::optional<std::chrono::steady_clock::time_point> interrupted;
    if (outcome == ScanOutcome::interrupted && checkpoint_valid) {
        try { interrupted = clock_(); }
        catch (...) { report_failure("scan.clock", "Scan checkpoint clock failed"); }
    }
    const std::scoped_lock lock(mutex_);
    interrupted_at_ = interrupted;
    status_.running = false;
    status_.outcome = outcome;
    committing_ = false;
}

} // namespace qvn::application
