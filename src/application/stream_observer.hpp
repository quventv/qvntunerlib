#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "application/recording_leases.hpp"
#include "application/stream_counters.hpp"
#include "application/tuner.hpp"

namespace qvn::application {

/// @brief Hears what happens to the leases and the receptions of the streams a session opens.
/// @details The observer is called after the lock of the opener is released, from the thread that made the change, in the order the
/// changes of one call happened, so it may call the library. Two threads that change things at once may be heard in either order.
class StreamObserver {
public:
    /// @brief Destroys the observer.
    virtual ~StreamObserver() = default;

    /// @brief A recording lease was taken.
    /// @param lease The lease.
    virtual void lease_taken(const RecordingLease& lease) noexcept = 0;

    /// @brief A recording lease was released by its holder.
    /// @param lease The lease.
    virtual void lease_released(const RecordingLease& lease) noexcept = 0;

    /// @brief A recording lease that nothing opened was dropped when its time ran out.
    /// @param lease The lease.
    virtual void lease_expired(const RecordingLease& lease) noexcept = 0;

    /// @brief A tuner was tuned for a reception.
    /// @param tuner The zero-based index of the tuner.
    virtual void reception_started(std::size_t tuner) noexcept = 0;

    /// @brief A tuner could not be tuned for a reception.
    /// @param tuner The zero-based index of the tuner.
    /// @param error Why.
    virtual void reception_failed(std::size_t tuner, TunerError error) noexcept = 0;

protected:
    /// @brief Only a derived class makes an observer.
    StreamObserver() = default;
    /// @brief Makes an observer as a copy of another, for a derived class.
    /// @param other The observer to copy.
    StreamObserver(const StreamObserver& other) = default;
    /// @brief Copies another observer into this one, for a derived class.
    /// @param other The observer to copy.
    /// @return This observer.
    StreamObserver& operator=(const StreamObserver& other) = default;
};

/// @brief What a reception of one tuner is doing, as far as the streams know.
struct ReceptionActivity {
    /// @brief The channel the tuner serves: the one a recording holds, else the one the oldest viewer watches.
    std::optional<std::uint32_t> channel{};
    /// @brief The bytes and the continuity errors of the multiplex the tuner took last.
    StreamCounts counts{};
};

/// @brief Tells what the receptions of the tuners are doing.
class ReceptionActivitySource {
public:
    /// @brief Destroys the source.
    virtual ~ReceptionActivitySource() = default;

    /// @brief Reads the activity of each tuner a reception ever ran on.
    /// @return One entry for each tuner up to the last that received; a tuner past them has never received.
    [[nodiscard]] virtual std::vector<ReceptionActivity> activity() const = 0;

protected:
    /// @brief Only a derived class makes a source.
    ReceptionActivitySource() = default;
    /// @brief Makes a source as a copy of another, for a derived class.
    /// @param other The source to copy.
    ReceptionActivitySource(const ReceptionActivitySource& other) = default;
    /// @brief Copies another source into this one, for a derived class.
    /// @param other The source to copy.
    /// @return This source.
    ReceptionActivitySource& operator=(const ReceptionActivitySource& other) = default;
};

} // namespace qvn::application
