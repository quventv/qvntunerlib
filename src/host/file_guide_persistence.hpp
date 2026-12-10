#pragma once

#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <cstddef>
#include <set>
#include <string>

#include <spdlog/logger.h>

#include "application/guide_persistence.hpp"
#include "host/atomic_snapshot_file.hpp"
#include "host/snapshot_log.hpp"

namespace qvn::host {

/// @brief What a snapshot of the guide may hold; the defaults are the limits of the host.
struct GuideSnapshotLimits {
    /// @brief The largest snapshot read or written, so that a damaged or hostile file cannot fill the memory of the host.
    std::size_t bytes = std::size_t{64} * 1024 * 1024;
    /// @brief The most events a snapshot holds, the capacity of the guide store of the host.
    std::size_t events = 200'000;
    /// @brief The longest text of a title or a description, far above what a broadcast event carries.
    std::size_t text = 65'536;
    /// @brief The most genres, ratings or components of one event, more than any descriptor loop holds.
    std::size_t entries = 256;
};

/// @brief Stores the events of the guide in one atomic, bounded JSON snapshot.
class FileGuidePersistence final : public application::GuidePersistence {
public:
    /// @brief Writes a complete snapshot to the given path.
    using SnapshotWriter = std::function<std::expected<void, SnapshotWriteFailure>(const std::filesystem::path&, std::string_view)>;

    /// @brief Opens a data-directory-backed store.
    /// @param directory The host's data directory.
    /// @param logger Receives named storage refusals without file paths or programme titles.
    /// @param writer Optional replacement implementation; otherwise uses the platform atomic file.
    /// @param limits What a snapshot may hold; the limits of the host when none are given.
    /// @exception std::invalid_argument The logger is null.
    FileGuidePersistence(const std::filesystem::path& directory, std::shared_ptr<spdlog::logger> logger, SnapshotWriter writer = {},
        GuideSnapshotLimits limits = {});

    /// @inheritdoc
    [[nodiscard]] std::vector<application::GuideEvent> load() noexcept override;

    /// @inheritdoc
    [[nodiscard]] std::expected<void, application::GuideSaveFailure> save(std::span<const application::GuideEvent> events, std::chrono::sys_seconds saved) noexcept override;

private:
    std::filesystem::path path_;
    SnapshotLog log_;
    SnapshotWriter writer_;
    GuideSnapshotLimits limits_;
    std::mutex mutex_;
};

} // namespace qvn::host
