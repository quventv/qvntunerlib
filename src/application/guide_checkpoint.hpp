#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <utility>

#include "application/diagnostics.hpp"
#include "application/guide_persistence.hpp"
#include "application/guide_store.hpp"
#include "application/wall_clock.hpp"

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
    std::unreachable();
}

/// @brief Keeps the guide through a restart: restores it into its store and saves what the store holds.
class GuideCheckpoint final {
public:
    /// @brief Makes the checkpoint of a store.
    /// @param store The store; it outlives this object.
    /// @param persistence Where snapshots go; it outlives this object.
    /// @param clock Answers the present instant; it outlives this object.
    /// @param diagnostics Takes the lines of the checkpoint; it outlives this object.
    GuideCheckpoint(GuideStore& store, GuidePersistence& persistence, const WallClock& clock, Diagnostics& diagnostics) noexcept
        : store_(store), persistence_(persistence), clock_(clock), diagnostics_(diagnostics)
    {
    }

    /// @brief Puts the events of the last snapshot into the store, those that have not ended first.
    /// @return The number of events the store took.
    [[nodiscard]] std::size_t restore();

    /// @brief Writes the events of the store that have not ended, when it stored any since the last write.
    /// @return What was done. A refusal is tried again at the next call, as the store has not been written.
    [[nodiscard]] GuideSaveOutcome save();

private:
    GuideStore& store_;
    GuidePersistence& persistence_;
    const WallClock& clock_;
    Diagnostics& diagnostics_;
    std::optional<std::uint64_t> written_;
};

} // namespace qvn::application
