#pragma once

#include <chrono>
#include <expected>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "application/guide_assembler.hpp"

namespace qvn::application {

/// @brief Names why a snapshot of the guide was not stored.
enum class GuideSaveFailure {
    /// @brief The events could not be turned into a snapshot, for want of memory or on a fault of the writer.
    not_prepared,
    /// @brief The events, as a snapshot, pass a limit of the storage.
    too_large,
    /// @brief Storage refused the snapshot and the earlier one stands.
    not_written,
    /// @brief The snapshot replaced the earlier one, and storage did not confirm it reached the disk.
    not_flushed,
};

/// @brief Gets the stable code of a failure to store a snapshot.
/// @param failure The failure.
/// @return The code, with static storage.
[[nodiscard]] constexpr std::string_view code_of(GuideSaveFailure failure) noexcept
{
    switch (failure) {
    case GuideSaveFailure::not_prepared: return "guide_snapshot.not_prepared";
    case GuideSaveFailure::too_large: return "guide_snapshot.too_large";
    case GuideSaveFailure::not_written: return "guide_snapshot.not_written";
    case GuideSaveFailure::not_flushed: return "guide_snapshot.not_flushed";
    }
    std::unreachable();
}

/// @brief Stores and restores the events of the guide.
class GuidePersistence {
public:
    virtual ~GuidePersistence() = default;
    GuidePersistence(const GuidePersistence&) = delete;
    GuidePersistence& operator=(const GuidePersistence&) = delete;

    /// @brief Loads the events of the last snapshot.
    /// @return The saved events; empty when no valid snapshot is available. Storage refusals are reported by the adapter.
    [[nodiscard]] virtual std::vector<GuideEvent> load() noexcept = 0;

    /// @brief Saves a complete set of events, replacing the earlier snapshot.
    /// @param events The events to keep.
    /// @param saved The instant of the snapshot, in universal time.
    /// @return Success or why the snapshot was not stored; a failure other than `not_flushed` leaves the earlier snapshot intact.
    [[nodiscard]] virtual std::expected<void, GuideSaveFailure> save(std::span<const GuideEvent> events, std::chrono::sys_seconds saved) noexcept = 0;

protected:
    GuidePersistence() = default;
};

/// @brief Disables persistence when the host has no data directory.
class DisabledGuidePersistence final : public GuidePersistence {
public:
    /// @inheritdoc
    [[nodiscard]] std::vector<GuideEvent> load() noexcept override { return {}; }
    /// @inheritdoc
    [[nodiscard]] std::expected<void, GuideSaveFailure> save(std::span<const GuideEvent>, std::chrono::sys_seconds) noexcept override { return {}; }
};

} // namespace qvn::application
