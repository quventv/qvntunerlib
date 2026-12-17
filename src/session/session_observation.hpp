#pragma once

#include <cstddef>
#include <expected>
#include <memory>
#include <vector>

#include "application/device_directory.hpp"
#include "application/device_inventory.hpp"
#include "application/diagnostics.hpp"
#include "application/multiplex_sharing.hpp"
#include "application/probed_readings.hpp"
#include "application/reception.hpp"
#include "application/signal_board.hpp"
#include "application/signal_probe.hpp"
#include "application/steady_clock.hpp"
#include "application/stream_observer.hpp"
#include "application/tuner_usage.hpp"
#include "qvntuner/error.hpp"
#include "qvntuner/session.hpp"
#include "session/activity_watcher.hpp"
#include "session/event_policy.hpp"
#include "session/stream_relay.hpp"

namespace qvn::session {

/// @brief What a session lets others see of itself: its devices, what holds each tuner, the signal and the probe, and the events that
/// tell when any of it changes.
/// @details It is one role of the session, apart from scanning and from streaming: it reads, it publishes and it probes, and it holds
/// no channel and starts no scan. It is made after the streams it watches and ended before them.
struct SessionObservation {
    /// @brief The most subscriptions to events a session serves at once.
    static constexpr std::size_t subscription_limit = 64;
    /// @brief The events the queue of a subscription holds before it overflows.
    static constexpr std::size_t subscription_queue = 64;

    /// @brief What the observation reads; each outlives it.
    struct Sources {
        /// @brief The devices of the machine.
        const application::DeviceInventory& inventory;
        /// @brief Who holds which tuner.
        application::MultiplexSharing& sharing;
        /// @brief The readings of the tuners.
        application::SignalBoard& signal;
        /// @brief Makes the reception a probe tunes.
        application::ReceptionFactory& receptions;
        /// @brief What the receptions of the streams are doing.
        const application::ReceptionActivitySource& streams;
        /// @brief The clock the probe and the readings measure with.
        const application::SteadyClock& clock;
    };

    /// @brief Makes the observation and starts its watcher, which sleeps until a subscription asks for it.
    /// @param sources What it reads.
    /// @param diagnostics Takes its lines; not null.
    /// @param reader Reads the session at one instant for the watcher.
    /// @param timing The paces of the watcher.
    SessionObservation(const Sources& sources, std::shared_ptr<application::Diagnostics> diagnostics, ActivityWatcher::Reader reader,
        ActivityTiming timing = ActivityTiming{});

    /// @brief Stops what it started.
    ~SessionObservation();

    SessionObservation(const SessionObservation&) = delete;
    SessionObservation& operator=(const SessionObservation&) = delete;

    /// @brief Stops the watcher, the probe and the subscriptions to events, in that order, and waits for them.
    void stop() noexcept;

    /// @brief Lists the devices with their positions, states and connections, merging what the machine lists now into the roster.
    /// @return The devices, or the reason the machine could not be asked.
    [[nodiscard]] std::expected<std::vector<qvntuner::Device>, qvntuner::Error> devices() const;

    /// @brief Reads what holds each tuner.
    /// @return One entry for each tuner.
    [[nodiscard]] std::vector<qvntuner::TunerOccupancy> tuners() const;

    /// @brief Takes the lines of the observation.
    std::shared_ptr<application::Diagnostics> diagnostics;
    /// @brief The devices at positions that do not change.
    application::DeviceDirectory directory;
    /// @brief The bus the events go through.
    SessionEventBus event_bus;
    /// @brief Carries what the directory learns to the bus.
    StreamRelay relay;
    /// @brief Reads what holds each tuner.
    application::TunerUsageReader usage;
    /// @brief Starts and stops the signal probe.
    application::SignalProbe probes;
    /// @brief The readings of the tuners, those of the probe included.
    application::ProbedReadings probed;
    /// @brief Reads the session and publishes what changed; declared last, so it is stopped before the members it reads.
    ActivityWatcher watcher;
};

} // namespace qvn::session