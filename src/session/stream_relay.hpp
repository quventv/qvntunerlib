#pragma once

#include <cstddef>

#include "application/device_directory.hpp"
#include "application/recording_leases.hpp"
#include "application/stream_observer.hpp"
#include "session/event_policy.hpp"

namespace qvn::session {

/// @brief Turns what happens to the leases and the receptions of the streams into the events and the failures a session keeps.
/// @details A lease becomes a lease event, which names no identifier. A reception that started clears the failure of its tuner, and
/// one that failed because the tuner failed or left sets it; one that did not lock is no failure of the tuner.
class StreamRelay final : public application::StreamObserver {
public:
    /// @brief Makes the relay of a session.
    /// @param bus Where the lease events go; it outlives the relay.
    /// @param directory Which keeps the failures of the tuners; it outlives the relay.
    StreamRelay(SessionEventBus& bus, application::DeviceDirectory& directory) noexcept : bus_(bus), directory_(directory) {}

    /// @inheritdoc
    void lease_taken(const application::RecordingLease& lease) noexcept override { publish(qvntuner::LeaseChange::taken, lease); }

    /// @inheritdoc
    void lease_released(const application::RecordingLease& lease) noexcept override { publish(qvntuner::LeaseChange::released, lease); }

    /// @inheritdoc
    void lease_expired(const application::RecordingLease& lease) noexcept override { publish(qvntuner::LeaseChange::expired, lease); }

    /// @inheritdoc
    void reception_started(std::size_t tuner) noexcept override { directory_.note_success(tuner); }

    /// @inheritdoc
    void reception_failed(std::size_t tuner, application::TunerError error) noexcept override
    {
        if (error == application::TunerError::failed || error == application::TunerError::gone) { directory_.note_failure(tuner); }
    }

private:
    /// @brief Publishes the event of a lease.
    /// @param change What happened to the lease.
    /// @param lease The lease.
    void publish(qvntuner::LeaseChange change, const application::RecordingLease& lease) noexcept
    {
        bus_.publish(qvntuner::Event{0, qvntuner::LeaseEvent{change, lease.channel, lease.tuner}});
    }

    /// @brief Where the lease events go.
    SessionEventBus& bus_;
    /// @brief Keeps the failures of the tuners.
    application::DeviceDirectory& directory_;
};

} // namespace qvn::session
