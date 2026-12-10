#pragma once

#include <chrono>
#include <expected>
#include <span>
#include <string_view>
#include <vector>

#include "application/guide_assembler.hpp"

namespace qvn::application {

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
    /// @return Success or a named storage refusal; a refusal leaves the earlier snapshot intact.
    [[nodiscard]] virtual std::expected<void, std::string_view> save(std::span<const GuideEvent> events, std::chrono::sys_seconds saved) noexcept = 0;

protected:
    GuidePersistence() = default;
};

/// @brief Disables persistence when the host has no data directory.
class DisabledGuidePersistence final : public GuidePersistence {
public:
    /// @inheritdoc
    [[nodiscard]] std::vector<GuideEvent> load() noexcept override { return {}; }
    /// @inheritdoc
    [[nodiscard]] std::expected<void, std::string_view> save(std::span<const GuideEvent>, std::chrono::sys_seconds) noexcept override { return {}; }
};

} // namespace qvn::application
