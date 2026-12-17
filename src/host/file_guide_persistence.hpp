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
#include "host/guide_snapshot_codec.hpp"
#include "host/snapshot_log.hpp"

namespace qvn::host {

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
    /// @brief The file of the snapshot.
    std::filesystem::path path_;
    /// @brief Receives the lines of the store.
    SnapshotLog log_;
    /// @brief Writes the snapshot, or empty for the atomic file.
    SnapshotWriter writer_;
    /// @brief What a snapshot may hold.
    GuideSnapshotLimits limits_;
    /// @brief Turns events into a snapshot and back.
    GuideSnapshotCodec codec_;
    /// @brief Serializes reading and writing.
    std::mutex mutex_;
};

} // namespace qvn::host
