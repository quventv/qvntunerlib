#pragma once

#include <algorithm>
#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <vector>

#include "application/carrier_plan.hpp"
#include "application/multiplex_key.hpp"
#include "application/scan_control.hpp"
#include "application/tuner.hpp"

namespace qvn::application {

/// @brief Reports one carrier group a scan left behind, and why.
using SkippedCarrier = ScanIssue;

/// @brief Reports where a scan stands, for whoever draws it.
struct ScanProgress {
    /// @brief The carrier groups consumed so far.
    std::size_t asked;
    /// @brief All groups, including newly discovered carriers.
    std::size_t total;
    /// @brief The service occurrences found so far.
    std::size_t services;
};

/// @brief Pairs a numbered service with the multiplex that carries it.
struct ReceivedService {
    /// @brief The surviving numbered service.
    NumberedService numbered;
    /// @brief Its exact carrier.
    MultiplexKey multiplex;
};

/// @brief Names why a numbered service cannot be received.
enum class ReceivedServiceError { missing_carrier };

/// @brief Converts a numbered occurrence only when it identifies its carrier.
[[nodiscard]] std::expected<ReceivedService, ReceivedServiceError> received_service(NumberedService service);

/// @brief Retains a partial scan while its tuner is released.
struct ScanCheckpoint {
    /// @brief The next pending group; a disappeared tuner leaves its group pending.
    std::size_t next_group = 0;
    /// @brief Occurrences read from consumed groups.
    std::vector<ScannedService> found;
    /// @brief The actual carrier of each read, to retain its exact parameters.
    std::vector<std::shared_ptr<const domain::Multiplex>> locked_carriers;
    /// @brief The last failure of each consumed unsuccessful group.
    std::vector<ScanIssue> issues;
    /// @brief The last failure of the pending interrupted group, until a retry completes it.
    std::optional<ScanIssue> pending_issue;

    /// @brief Gets the issues of consumed groups plus the interrupted candidate, if any.
    [[nodiscard]] std::vector<ScanIssue> reported_issues() const
    {
        auto result = issues;
        if (pending_issue) { result.push_back(*pending_issue); }
        return result;
    }
    /// @brief The number of groups appended from discovered delivery descriptors.
    std::size_t discovered_groups = 0;
    /// @brief Whether the discovery limit has already been reported.
    bool discovery_limited = false;
};

/// @brief Holds what a scan found.
struct ScanReport {
    /// @brief The services, numbered with the exact carrier of each surviving occurrence.
    std::vector<ReceivedService> services;
    /// @brief Issues from failed or still-unasked groups, in scan order.
    std::vector<SkippedCarrier> skipped;
    /// @brief Whether the scan was interrupted by a lost or busy tuner or a stop request.
    bool interrupted = false;
    /// @brief Numbered occurrences without a carrier; a programming fault.
    std::size_t discarded = 0;
    /// @brief Whether discovery first reached the bounded limit on this attempt.
    bool discovery_truncated = false;

    /// @brief Tells a lost tuner from a stop request, which both interrupt a scan.
    /// @return True if the tuner left during the scan; otherwise, false.
    [[nodiscard]] bool tuner_left() const
    {
        return std::ranges::any_of(skipped, [](const SkippedCarrier& each) { return each.reason == TunerError::gone; });
    }
};

/// @brief Scans ordered carrier alternatives and numbers the services of the first lock per group.
class ScanUseCase final {
public:
    /// @brief The times a busy tuner is asked again before the scan stops with its candidate pending.
    static constexpr int busy_retries = 3;
    /// @brief The most additional carrier groups admitted from the air.
    static constexpr std::size_t max_discovered_groups = 64;

    /// @brief Makes the use case.
    /// @param numbering The numbering applied to the services found.
    /// @param wait_while_busy Called before a busy tuner is asked again.
    ScanUseCase(const ChannelNumbering& numbering, std::function<void()> wait_while_busy);

    /// @brief Scans an explicit flat list, each carrier as its own group.
    /// @param carriers Carriers that outlive this call, none null.
    [[nodiscard]] ScanReport scan(Tuner& tuner, std::span<const domain::Multiplex* const> carriers,
        const std::function<void(const ScanProgress&)>& on_progress, const std::function<bool()>& stop = {}, ScanSignalObserver* observer = nullptr) const;

    /// @brief Continues a grouped scan at the checkpoint.
    /// @param tuner The tuner to ask.
    /// @param groups The ordered plan; discovered exact keys are appended once.
    /// @param checkpoint The progress and occurrences retained across attempts.
    /// @param on_progress Called after each consumed group.
    /// @param stop Asked before every tune and after reading a group.
    /// @param observer The optional scan-time signal receiver.
    /// @return What was found. A disappeared or busy device or cancellation leaves the interrupted group pending.
    /// @details An auto-detecting device is recorded with the generation it reports, else the requested one.
    [[nodiscard]] ScanReport scan_groups(Tuner& tuner, std::vector<CarrierAlternatives>& groups, ScanCheckpoint& checkpoint,
        const std::function<void(const ScanProgress&)>& on_progress, const std::function<bool()>& stop = {}, ScanSignalObserver* observer = nullptr) const;

private:
    /// @brief What the carriers of one group came to: an issue, the carriers the air named, and why the scan halted.
    struct GroupOutcome {
        std::optional<ScanIssue> issue;
        std::vector<std::shared_ptr<const domain::Multiplex>> discovered;
        std::optional<TunerError> halted;
    };

    /// @brief Asks the alternatives of a group in order, until one locks or the scan has to halt.
    [[nodiscard]] GroupOutcome scan_group(Tuner& tuner, const CarrierDiscovery* discovery, const CarrierAlternatives& group,
        ScanCheckpoint& checkpoint, std::set<MultiplexKey>& known, const std::function<bool()>& stop, ScanSignalObserver* observer) const;

    [[nodiscard]] std::expected<void, TunerError> tune(Tuner& tuner, const domain::Multiplex& carrier,
        const std::function<bool()>& stop, ScanSignalObserver* observer) const;

    const ChannelNumbering& numbering_;
    std::function<void()> wait_while_busy_;
};

} // namespace qvn::application
