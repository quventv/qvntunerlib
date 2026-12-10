#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string_view>

#include "application/guide_persistence.hpp"
#include "application/guide_store.hpp"

namespace qvn::application {

/// @brief Names what a call to save did.
enum class GuideSaveOutcome {
    /// @brief The snapshot was replaced.
    saved,
    /// @brief No event was stored since the last snapshot, so nothing was written.
    unchanged,
    /// @brief Storage refused the snapshot; the earlier one stands.
    refused,
};

/// @brief Gets the stable code a save outcome has in logs.
/// @param outcome The outcome.
/// @return The code, `saved`, `unchanged` or `refused`.
[[nodiscard]] constexpr std::string_view code_of(GuideSaveOutcome outcome) noexcept
{
    switch (outcome) {
    case GuideSaveOutcome::saved: return "saved";
    case GuideSaveOutcome::unchanged: return "unchanged";
    case GuideSaveOutcome::refused: return "refused";
    }
    return "refused";
}

/// @brief Keeps the guide through a restart: restores it into its store and saves what the store holds.
class GuideCheckpoint final {
public:
    /// @brief Makes the checkpoint of a store.
    /// @param store The store; it outlives this object.
    /// @param persistence Where snapshots go; it outlives this object.
    /// @param clock Answers the present instant, in universal time.
    GuideCheckpoint(GuideStore& store, GuidePersistence& persistence, std::function<std::chrono::sys_seconds()> clock);

    /// @brief Puts the events of the last snapshot into the store, those that have not ended first.
    /// @return The number of events the store took.
    [[nodiscard]] std::size_t restore();

    /// @brief Writes the events of the store that have not ended, when it stored any since the last write.
    /// @return What was done. A refusal is tried again at the next call, as the store has not been written.
    [[nodiscard]] GuideSaveOutcome save();

private:
    GuideStore& store_;
    GuidePersistence& persistence_;
    std::function<std::chrono::sys_seconds()> clock_;
    std::optional<std::uint64_t> written_;
};

} // namespace qvn::application
