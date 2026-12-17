#include "application/scan_use_case.hpp"

#include <optional>
#include <set>
#include <utility>

namespace qvn::application {

namespace {

/// @brief Tells whether a refusal ends the scan, since a tuner gone or taken refuses every carrier left.
/// @param error The refusal.
/// @return True for `gone` and `busy`.
[[nodiscard]] constexpr bool halts_scan(TunerError error) noexcept
{
    return error == TunerError::gone || error == TunerError::busy;
}

} // namespace

std::expected<ReceivedService, ReceivedServiceError> received_service(NumberedService service)
{
    if (!service.service.carrier) { return std::unexpected(ReceivedServiceError::missing_carrier); }
    const auto carrier = *service.service.carrier;
    return ReceivedService{std::move(service), carrier};
}

ScanUseCase::ScanUseCase(const ChannelNumbering& numbering, std::function<void()> wait_while_busy)
    : numbering_(numbering), wait_while_busy_(std::move(wait_while_busy)) {}

ScanReport ScanUseCase::scan(Tuner& tuner, std::span<const domain::Multiplex* const> carriers,
    const std::function<void(const ScanProgress&)>& on_progress, const std::function<bool()>& stop, ScanSignalObserver* observer) const
{
    std::vector<CarrierAlternatives> groups;
    groups.reserve(carriers.size());
    for (const auto* carrier : carriers) {
        groups.emplace_back(std::shared_ptr<const domain::Multiplex>(std::shared_ptr<void>{}, carrier));
    }
    ScanCheckpoint checkpoint;
    return scan_groups(tuner, groups, checkpoint, on_progress, stop, observer);
}

namespace {

/// @brief Collects the identity of every carrier the scan has asked or may ask, so that one is not added twice.
/// @param groups The groups of the scan.
/// @param checkpoint What the scan kept so far.
/// @return The identities.
std::set<MultiplexKey> known_carriers(const std::vector<CarrierAlternatives>& groups, const ScanCheckpoint& checkpoint)
{
    MultiplexKeyReader reader;
    std::set<MultiplexKey> known;
    for (const auto& group : groups) {
        for (const auto& candidate : group.candidates()) { known.insert(reader.read(*candidate)); }
    }
    // Auto-detected identities may differ from the plan.
    for (const auto& carrier : checkpoint.locked_carriers) {
        if (carrier) { known.insert(reader.read(*carrier)); }
    }
    for (const auto& issue : checkpoint.issues) { known.insert(issue.multiplex); }
    return known;
}

/// @brief Keeps the services a locked carrier gave, or tells why it gave none.
/// @param checkpoint Takes the carrier and its services.
/// @param selected The carrier that locked.
/// @param key The identity of that carrier.
/// @param services What the tuner read from it.
/// @return The issue to report, or nothing when the services were read.
std::optional<ScanIssue> keep_lock(ScanCheckpoint& checkpoint, std::shared_ptr<const domain::Multiplex> selected, const MultiplexKey& key,
    std::expected<std::vector<ScannedService>, TunerError>& services)
{
    if (!services) { return ScanIssue{key, services.error()}; }
    checkpoint.locked_carriers.push_back(std::move(selected));
    for (auto& service : *services) {
        service.carrier = key;
        checkpoint.found.push_back(std::move(service));
    }
    return std::nullopt;
}

/// @brief Adds the carriers the air named as groups of their own, up to the limit, once each.
/// @param discovered The carriers the air named; each one taken is moved out.
/// @param known The identities already asked or to be asked; each one added is recorded.
/// @param groups The groups of the scan, which receive the new ones.
/// @param checkpoint Counts the groups added and tells whether the limit was reported.
/// @param report Tells that the limit was reached.
void append_discovered(std::vector<std::shared_ptr<const domain::Multiplex>>& discovered, std::set<MultiplexKey>& known,
    std::vector<CarrierAlternatives>& groups, ScanCheckpoint& checkpoint, ScanReport& report)
{
    MultiplexKeyReader reader;
    for (auto& candidate : discovered) {
        if (!candidate || known.contains(reader.read(*candidate))) { continue; }
        if (checkpoint.discovered_groups == ScanUseCase::max_discovered_groups) {
            if (!checkpoint.discovery_limited) {
                report.discovery_truncated = true;
                checkpoint.discovery_limited = true;
            }
            break;
        }
        known.insert(reader.read(*candidate));
        groups.emplace_back(std::move(candidate));
        ++checkpoint.discovered_groups;
    }
}

} // namespace

ScanUseCase::GroupOutcome ScanUseCase::scan_group(Tuner& tuner, const CarrierDiscovery* discovery, const CarrierAlternatives& group,
    ScanCheckpoint& checkpoint, std::set<MultiplexKey>& known, const std::function<bool()>& stop, ScanSignalObserver* observer) const
{
    GroupOutcome outcome;
    MultiplexKeyReader reader;
    const auto stopped = [&stop] { return stop && stop(); };
    for (const auto& candidate : group.candidates()) {
        if (stopped()) { outcome.halted = TunerError::cancelled; break; }
        const auto locked = tune(tuner, *candidate, stop, observer);
        if (stopped()) { outcome.halted = TunerError::cancelled; break; }
        if (!locked) {
            if (locked.error() == TunerError::cancelled) { outcome.halted = TunerError::cancelled; break; }
            outcome.issue = ScanIssue{reader.read(*candidate), locked.error()};
            if (halts_scan(locked.error())) { outcome.halted = locked.error(); break; }
            continue;
        }
        auto services = tuner.read_services();
        if (stopped()) { outcome.halted = TunerError::cancelled; break; }
        if (!services && (services.error() == TunerError::cancelled || services.error() == TunerError::gone)) {
            outcome.halted = services.error();
            if (*outcome.halted == TunerError::gone) { outcome.issue = ScanIssue{reader.read(*candidate), *outcome.halted}; }
            break;
        }
        const bool has_evidence = services || services.error() == TunerError::plp_required || services.error() == TunerError::plp_unsupported;
        auto actual = discovery && has_evidence ? discovery->actual_carrier() : nullptr;
        if (actual && actual->frequency() != candidate->frequency()) {
            outcome.issue = ScanIssue{reader.read(*candidate), TunerError::failed};
            break;
        }
        const auto selected = actual ? actual : candidate;
        const auto key = reader.read(*selected);
        known.insert(key);
        outcome.issue = keep_lock(checkpoint, selected, key, services);
        if (discovery && has_evidence) {
            outcome.discovered = discovery->discovered_carriers();
        }
        break;
    }
    return outcome;
}

ScanReport ScanUseCase::scan_groups(Tuner& tuner, std::vector<CarrierAlternatives>& groups, ScanCheckpoint& checkpoint,
    const std::function<void(const ScanProgress&)>& on_progress, const std::function<bool()>& stop, ScanSignalObserver* observer) const
{
    ScanReport report;
    MultiplexKeyReader reader;
    const auto* discovery = dynamic_cast<const CarrierDiscovery*>(&tuner);
    auto known = known_carriers(groups, checkpoint);
    std::optional<TunerError> halted;
    const auto stopped = [&stop] { return stop && stop(); };
    while (checkpoint.next_group < groups.size()) {
        if (stopped()) { halted = TunerError::cancelled; break; }
        auto outcome = scan_group(tuner, discovery, groups[checkpoint.next_group], checkpoint, known, stop, observer);
        halted = outcome.halted;
        if (halted) {
            if (halts_scan(*halted) && outcome.issue) { checkpoint.pending_issue = outcome.issue; }
            if (on_progress) { on_progress({checkpoint.next_group, groups.size(), checkpoint.found.size()}); }
            break;
        }
        checkpoint.pending_issue.reset();
        if (outcome.issue) { checkpoint.issues.push_back(*outcome.issue); }
        ++checkpoint.next_group;
        append_discovered(outcome.discovered, known, groups, checkpoint, report);
        if (on_progress) { on_progress({checkpoint.next_group, groups.size(), checkpoint.found.size()}); }
    }

    report.interrupted = halted.has_value();
    report.skipped = checkpoint.reported_issues();
    if (halted && *halted != TunerError::cancelled) {
        for (std::size_t at = checkpoint.next_group + (checkpoint.pending_issue ? 1 : 0); at < groups.size(); ++at) {
            report.skipped.push_back({reader.read(*groups[at].candidates().front()), *halted});
        }
    }
    for (auto& numbered : numbering_.number(checkpoint.found)) {
        auto received = received_service(std::move(numbered));
        if (received) { report.services.push_back(std::move(*received)); }
        else { ++report.discarded; }
    }
    return report;
}

std::expected<void, TunerError> ScanUseCase::tune(Tuner& tuner, const domain::Multiplex& carrier,
    const std::function<bool()>& stop, ScanSignalObserver* observer) const
{
    /// @brief Passes the readings of one attempt on, and notes whether any came.
    class AttemptObserver final : public ScanSignalObserver {
    public:
        /// @brief Makes the observer of one attempt.
        /// @param target Takes the readings; it outlives the observer.
        explicit AttemptObserver(ScanSignalObserver& target) : target_(target) {}

        /// @inheritdoc
        void observed(const domain::Multiplex& multiplex, const SignalReading& reading) noexcept override
        {
            seen_ = true;
            target_.observed(multiplex, reading);
        }
        /// @brief Tells whether any reading came during the attempt.
        /// @return True when one did.
        bool seen() const noexcept { return seen_; }

    private:
        /// @brief Takes the readings.
        ScanSignalObserver& target_;
        /// @brief Whether a reading came.
        bool seen_ = false;
    };

    for (int attempt = 0;; ++attempt) {
        if (stop && stop()) { return std::unexpected(TunerError::cancelled); }
        std::optional<AttemptObserver> attempt_signal;
        if (observer) {
            observer->observed(carrier, SignalReading{});
            attempt_signal.emplace(*observer);
        }
        auto locked = tuner.tune(carrier, attempt_signal ? &*attempt_signal : nullptr);
        if (locked && attempt_signal && !attempt_signal->seen()) {
            observer->observed(carrier, SignalReading{true, std::nullopt, std::nullopt, std::nullopt});
        }
        if (locked || locked.error() != TunerError::busy || attempt == busy_retries) { return locked; }
        wait_while_busy_();
    }
}

} // namespace qvn::application
