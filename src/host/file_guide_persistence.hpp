#pragma once

#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <set>
#include <string>

#include <spdlog/logger.h>

#include "application/guide_persistence.hpp"
#include "host/atomic_snapshot_file.hpp"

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
    /// @exception std::invalid_argument The logger is null.
    FileGuidePersistence(std::filesystem::path directory, std::shared_ptr<spdlog::logger> logger, SnapshotWriter writer = {});

    /// @inheritdoc
    [[nodiscard]] std::vector<application::GuideEvent> load() noexcept override;

    /// @inheritdoc
    [[nodiscard]] std::expected<void, application::GuideSaveFailure> save(std::span<const application::GuideEvent> events, std::chrono::sys_seconds saved) noexcept override;

private:
    void warn_once(std::string_view reason) noexcept;
    // Debug only; never a text naming a path or a programme.
    void note_cause(std::string_view cause) noexcept;
    // Debug only; the text of the exception being handled.
    void note_handled() noexcept;

    std::filesystem::path path_;
    std::shared_ptr<spdlog::logger> logger_;
    SnapshotWriter writer_;
    std::mutex mutex_;
    std::set<std::string> warned_;
};

} // namespace qvn::host
