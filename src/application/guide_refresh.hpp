#pragma once

#include <cstddef>
#include <expected>
#include <memory>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

#include "application/multiplex_sharing.hpp"
#include "domain/multiplex.hpp"

namespace qvn::application {

/// @brief Names why a guide refresh was not started.
enum class GuideRefreshStartError {
    /// @brief A refresh is already running.
    already_running,
    /// @brief The line-up names no carrier to visit.
    empty_lineup,
    /// @brief The worker of the refresh could not be created.
    worker_unavailable,
};

/// @brief Gets the stable code of a refusal to refresh the guide.
/// @param error The refusal.
/// @return The code.
[[nodiscard]] constexpr std::string_view code_of(GuideRefreshStartError error) noexcept
{
    switch (error) {
    case GuideRefreshStartError::already_running: return "guide.refresh_running";
    case GuideRefreshStartError::empty_lineup: return "guide.refresh_empty_lineup";
    case GuideRefreshStartError::worker_unavailable: return "guide.refresh_worker_unavailable";
    }
    std::unreachable();
}

/// @brief Names how the last refresh ended.
enum class GuideRefreshOutcome {
    /// @brief No refresh has ended since the process started.
    none,
    /// @brief Every carrier was visited or given up for want of a tuner.
    completed,
    /// @brief The caller stopped the refresh.
    interrupted,
    /// @brief A fault ended the refresh before it had visited every carrier.
    failed,
};

/// @brief Gets the stable code of an outcome.
/// @param outcome The outcome.
/// @return The code.
[[nodiscard]] constexpr std::string_view code_of(GuideRefreshOutcome outcome) noexcept
{
    switch (outcome) {
    case GuideRefreshOutcome::none: return "none";
    case GuideRefreshOutcome::completed: return "completed";
    case GuideRefreshOutcome::interrupted: return "interrupted";
    case GuideRefreshOutcome::failed: return "failed";
    }
    std::unreachable();
}

/// @brief Describes where a guide refresh stands.
struct GuideRefreshStatus {
    /// @brief Whether a refresh is running.
    bool running = false;
    /// @brief The carriers the running or last refresh has to visit.
    std::size_t total = 0;
    /// @brief The carriers it read the guide of.
    std::size_t visited = 0;
    /// @brief The carriers it gave up: no tuner came free in time, the tuner was taken away or would not lock.
    std::size_t skipped = 0;
    /// @brief The events the guide holds now.
    std::size_t events = 0;
    /// @brief How the last refresh that ended did so.
    GuideRefreshOutcome outcome = GuideRefreshOutcome::none;
    /// @brief The refusal of the last attempted start, if it was not accepted.
    std::optional<GuideRefreshStartError> start_refusal{};
};

/// @brief Starts, stops and describes guide refreshes.
class GuideRefreshControl {
public:
    virtual ~GuideRefreshControl() = default;

    /// @brief Starts a refresh that runs on its own.
    /// @return Nothing once it is under way, or why it was not started.
    [[nodiscard]] virtual std::expected<void, GuideRefreshStartError> start() = 0;

    /// @brief Requests that the refresh stop, without waiting; does nothing when none runs.
    virtual void request_stop() noexcept = 0;

    /// @brief Gets where the refresh stands.
    /// @return The status, read at once.
    [[nodiscard]] virtual GuideRefreshStatus status() const = 0;

protected:
    GuideRefreshControl() = default;
    GuideRefreshControl(const GuideRefreshControl&) = default;
    GuideRefreshControl& operator=(const GuideRefreshControl&) = default;
};

/// @brief Holds a tuner for a refresh and says when it is wanted elsewhere.
class GuideTunerLease {
public:
    virtual ~GuideTunerLease() = default;

    /// @brief Gets the tuner held.
    /// @return The zero-based index of the tuner.
    [[nodiscard]] virtual std::size_t tuner() const = 0;

    /// @brief Tells whether the tuner was taken away for a viewer or a recording.
    /// @return True from the moment it was.
    [[nodiscard]] virtual bool revoked() const noexcept = 0;

protected:
    GuideTunerLease() = default;
    GuideTunerLease(const GuideTunerLease&) = default;
    GuideTunerLease& operator=(const GuideTunerLease&) = default;
};

/// @brief Hands out the tuners a refresh may use while nobody else wants them.
class GuideTunerSource {
public:
    virtual ~GuideTunerSource() = default;

    /// @brief Takes a tuner nobody holds.
    /// @return The lease, or `LeaseError::tuner_busy` when every tuner is held.
    [[nodiscard]] virtual std::expected<std::unique_ptr<GuideTunerLease>, LeaseError> reserve() = 0;

protected:
    GuideTunerSource() = default;
    GuideTunerSource(const GuideTunerSource&) = default;
    GuideTunerSource& operator=(const GuideTunerSource&) = default;
};

/// @brief Names the carriers a refresh visits.
class CarrierSource {
public:
    virtual ~CarrierSource() = default;

    /// @brief Gets the carriers.
    /// @return Each carrier once, in the order of the line-up.
    [[nodiscard]] virtual std::vector<std::shared_ptr<const domain::Multiplex>> carriers() const = 0;

protected:
    CarrierSource() = default;
    CarrierSource(const CarrierSource&) = default;
    CarrierSource& operator=(const CarrierSource&) = default;
};

} // namespace qvn::application
