#pragma once

#include <atomic>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <cstddef>
#include <set>

#include <spdlog/logger.h>

#include "application/lineup_persistence.hpp"
#include "host/atomic_snapshot_file.hpp"
#include "host/snapshot_log.hpp"

namespace qvn::host {

/// @brief What a snapshot of the line-up may hold; the defaults are the limits of the host.
struct LineupSnapshotLimits {
    /// @brief The largest snapshot read or written, so that a damaged or hostile file cannot fill the memory of the host.
    std::size_t bytes = std::size_t{16} * 1024 * 1024;
    /// @brief The most channels a snapshot holds, above the line-up of any one reception area.
    std::size_t channels = 10'000;
    /// @brief The longest name of a channel or a provider, in bytes.
    std::size_t name = 4096;
    /// @brief The most streams a service describes; a programme map holds fewer than a thousand.
    std::size_t components = 4096;
};

/// @brief Stores versioned line-ups in one atomic, bounded JSON snapshot.
class FileLineupPersistence final : public application::LineupPersistence {
public:
    /// @brief Writes a complete snapshot to the given path.
    using SnapshotWriter = std::function<std::expected<void, SnapshotWriteFailure>(const std::filesystem::path&, std::string_view)>;

    /// @brief Opens a data-directory-backed store.
    /// @param directory The host's data directory.
    /// @param logger Receives named storage refusals without file paths or channel names.
    /// @param writer Optional replacement implementation; otherwise uses the platform atomic file.
    /// @param limits What a snapshot may hold; the limits of the host when none are given.
    FileLineupPersistence(const std::filesystem::path& directory, std::shared_ptr<spdlog::logger> logger, SnapshotWriter writer = {}, LineupSnapshotLimits limits = {});

    /// @inheritdoc
    [[nodiscard]] std::vector<application::Channel> load() noexcept override;
    /// @inheritdoc
    [[nodiscard]] std::expected<void, std::string_view> save(std::span<const application::Channel> channels) noexcept override;
    /// @inheritdoc
    [[nodiscard]] std::uint64_t generation() const noexcept override;
    /// @inheritdoc
    [[nodiscard]] std::expected<std::uint64_t, application::ScanGenerationError> begin_scan(std::span<const application::Channel> channels) noexcept override;

private:
    [[nodiscard]] std::expected<void, SnapshotWriteFailure> persist(std::span<const application::Channel> channels, std::uint64_t generation) noexcept;

    std::filesystem::path path_;
    SnapshotLog log_;
    SnapshotWriter writer_;
    LineupSnapshotLimits limits_;
    mutable std::mutex mutex_;
    std::atomic<std::uint64_t> generation_{0};
};

} // namespace qvn::host
