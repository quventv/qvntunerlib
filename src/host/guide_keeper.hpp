#pragma once

#include <chrono>
#include <cstddef>
#include <filesystem>
#include <memory>
#include <optional>

#include <spdlog/logger.h>

#include "application/guide_checkpoint.hpp"
#include "application/guide_persistence.hpp"
#include "application/guide_saver.hpp"
#include "session/session_access.hpp"

namespace qvn::host {

/// @brief Keeps the guide of a session through a restart: restores its snapshot, saves the events on an interval and once more at the end.
/// @details The session owns the events and the refresh that fills them; this object owns only the file. It holds the session
/// state, so the last save finds the store alive. Without a data folder there is nothing to save to, so no thread saves.
class GuideKeeper final {
public:
    /// @brief Sets how the guide is kept.
    struct Options {
        /// @brief The folder of `guide.json`; empty keeps no snapshot.
        std::filesystem::path data;
        /// @brief The time between two saves.
        std::chrono::milliseconds save_interval = application::GuideSaver::default_interval;
    };

    /// @brief Restores the snapshot; saving starts with `start_saving`.
    /// @param session The session whose guide is kept; it is not moved from.
    /// @param log Takes the lines of the snapshot store.
    /// @param options How the guide is kept.
    /// @pre The session was not moved from, the logger is not null and the save interval is longer than zero.
    GuideKeeper(const qvntuner::Session& session, const std::shared_ptr<spdlog::logger>& log, const Options& options);

    GuideKeeper(const GuideKeeper&) = delete;
    GuideKeeper& operator=(const GuideKeeper&) = delete;

    /// @brief Gets how many events the snapshot gave back.
    /// @return The count of events the store took.
    [[nodiscard]] std::size_t restored() const noexcept { return restored_; }

    /// @brief Starts saving the guide: once at once, then at every interval and once more when this object is destroyed.
    /// @details The host calls it after the initial listening, so that the first save holds what that listening gathered and not
    /// only what the snapshot gave back. It does nothing without a data folder, and when saving has started.
    /// @exception std::system_error The thread that saves could not be created.
    void start_saving();

    /// @brief Tells whether the guide is being saved.
    /// @return `false` before `start_saving` and without a data folder, where no thread is started to try.
    [[nodiscard]] bool saving() const noexcept { return saver_.has_value(); }

private:
    /// @brief Keeps the state of the session alive.
    qvntuner::SessionAccess::Hold held_;
    /// @brief How the guide is kept.
    Options options_;
    /// @brief The store of the snapshot.
    std::unique_ptr<application::GuidePersistence> persistence_;
    /// @brief Restores and saves the events.
    application::GuideCheckpoint checkpoint_;
    /// @brief How many events the snapshot gave back.
    std::size_t restored_;
    /// @brief Saves on an interval; last, so its final save runs first.
    std::optional<application::GuideSaver> saver_;
};

} // namespace qvn::host