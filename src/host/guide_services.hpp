#pragma once

#include <chrono>
#include <cstddef>
#include <filesystem>
#include <memory>
#include <optional>

#include <spdlog/logger.h>

#include "application/diagnostics.hpp"
#include "application/guide_checkpoint.hpp"
#include "application/guide_persistence.hpp"
#include "application/guide_refresh_job.hpp"
#include "application/guide_saver.hpp"
#include "application/guide_store.hpp"
#include "application/lineup.hpp"
#include "application/lineup_carriers.hpp"
#include "application/multiplex_sharing.hpp"
#include "application/network_clock.hpp"
#include "application/reception.hpp"
#include "application/sharing_guide_tuners.hpp"
#include "application/steady_clock.hpp"
#include "application/wall_clock.hpp"
#include "delivery/native_api_frontend.hpp"

namespace qvn::host {

/// @brief What the guide of a host is made of: its snapshot, the refresh of its events and the routes that serve them.
/// @details The host builds it once the line-up and the reception exist. The snapshot is restored when it is made, saved on
/// an interval from `start_saving` and once more when it is destroyed, and a refresh runs on tuners nobody holds. Without a data
/// folder there is nothing to save to, so no thread saves. Destroy it after the frontend
/// that mounts its routes.
class GuideServices final {
public:
    /// @brief What the guide reads from the host; every reference outlives the services and the pointers are shared.
    struct Parts {
        /// @brief The line-up whose carriers a refresh visits and whose services the routes describe.
        const application::Lineup& lineup;
        /// @brief Shares the tuners; a refresh takes only those nobody holds.
        application::MultiplexSharing& sharing;
        /// @brief Keeps the events.
        application::GuideStore& events;
        /// @brief Compares the local clock with the broadcast time.
        const application::NetworkClock& network;
        /// @brief Says which events have ended.
        const application::WallClock& wall;
        /// @brief Measures the waits of a refresh and the interval of the saves.
        const application::SteadyClock& steady;
        /// @brief Makes the streams a refresh reads.
        application::ReceptionFactory& reception;
        /// @brief Takes the lines of the guide, of its routes and of its refresh.
        std::shared_ptr<application::Diagnostics> diagnostics;
        /// @brief Takes the lines of the snapshot store.
        std::shared_ptr<spdlog::logger> log;
    };

    /// @brief Sets how the guide is kept.
    struct Options {
        /// @brief The folder of `guide.json`; empty keeps no snapshot.
        std::filesystem::path data;
        /// @brief The most events a snapshot holds, the capacity of the store.
        std::size_t most_events;
        /// @brief The time between two saves.
        std::chrono::milliseconds save_interval = application::GuideSaver::default_interval;
    };

    /// @brief Restores the snapshot and prepares the refresh; saving starts with `start_saving`.
    /// @param parts What the guide reads.
    /// @param options How it is kept.
    /// @pre The diagnostics port and the logger of the parts are not null, and the save interval is longer than zero.
    GuideServices(const Parts& parts, const Options& options);

    GuideServices(const GuideServices&) = delete;
    GuideServices& operator=(const GuideServices&) = delete;

    /// @brief Gets how many events the snapshot gave back.
    /// @return The count of events the store took.
    [[nodiscard]] std::size_t restored() const noexcept { return restored_; }

    /// @brief Starts saving the guide: once at once, then at every interval and once more when the services are destroyed.
    /// @details The host calls it after the initial listening, so that the first save holds what that listening gathered and not
    /// only what the snapshot gave back. It does nothing without a data folder, where nothing is kept, and when saving has started.
    /// @exception std::system_error The thread that saves could not be created.
    void start_saving();

    /// @brief Gets the control of the refresh, the one the routes start.
    /// @return The control, valid while the services live.
    [[nodiscard]] application::GuideRefreshControl& refresh() noexcept { return refresh_; }

    /// @brief Tells whether the guide is being saved.
    /// @return `false` before `start_saving` and without a data folder, where no thread is started to try.
    [[nodiscard]] bool saving() const noexcept { return saver_.has_value(); }

    /// @brief Makes the groups of routes of the line-up, the guide and its refresh.
    /// @details Call it once: a second call makes a second set of groups, and mounting both puts two groups on the same routes.
    /// @return The groups, each holding references to these services.
    [[nodiscard]] delivery::NativeApiFrontend::RouteGroups routes();

private:
    Parts parts_;
    Options options_;
    std::unique_ptr<application::GuidePersistence> persistence_;
    application::GuideCheckpoint checkpoint_;
    std::size_t restored_;
    application::LineupCarriers carriers_;
    application::SharingGuideTuners tuners_;
    // Declared before the refresh, so the last save follows it.
    std::optional<application::GuideSaver> saver_;
    application::GuideRefreshJob refresh_;
};

} // namespace qvn::host