#pragma once

#include <atomic>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <set>

#include <spdlog/logger.h>

#include "application/lineup_persistence.hpp"
#include "host/atomic_snapshot_file.hpp"

namespace qvn::host {

/// @brief Stores versioned line-ups in one atomic, bounded JSON snapshot.
class FileLineupPersistence final : public application::LineupPersistence {
public:
    /// @brief Writes a complete snapshot to the given path.
    using SnapshotWriter = std::function<std::expected<void, SnapshotWriteFailure>(const std::filesystem::path&, std::string_view)>;

    /// @brief Opens a data-directory-backed store.
    /// @param directory The host's data directory.
    /// @param logger Receives named storage refusals without file paths or channel names.
    /// @param writer Optional replacement implementation; otherwise uses the platform atomic file.
    FileLineupPersistence(std::filesystem::path directory, std::shared_ptr<spdlog::logger> logger, SnapshotWriter writer = {});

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
    void warn_once(std::string_view reason) noexcept;
    // Debug only; never a text naming a path or channel.
    void note_cause(std::string_view cause) noexcept;
    // Inside a handler only: notes the exception being handled.
    void note_handled() noexcept;
    [[nodiscard]] bool reject_file() noexcept;

    std::filesystem::path path_;
    std::shared_ptr<spdlog::logger> logger_;
    SnapshotWriter writer_;
    mutable std::mutex mutex_;
    std::atomic<std::uint64_t> generation_{0};
    std::set<std::string> warned_;
};

} // namespace qvn::host
