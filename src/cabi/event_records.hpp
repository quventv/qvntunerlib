#pragma once

#include "qvntuner/events.hpp"
#include "qvntuner/qvntuner.h"

namespace qvn::cabi {

/// @brief Turns the events of the C++ interface into the records of the C interface.
/// @details Every record has its `struct_size` set. Each overload names the event it maps, so an event added to the C++ interface
/// is mapped by adding an overload and a branch in the callback sink, which does not compile without it.
class EventRecords final {
public:
    /// @brief Maps the progress or the end of a scan.
    /// @param event The event.
    /// @return The record.
    [[nodiscard]] qvn_scan_event of(const qvntuner::ScanEvent& event) const noexcept;
    /// @brief Maps a change of the line-up.
    /// @param event The event.
    /// @return The record.
    [[nodiscard]] qvn_lineup_event of(const qvntuner::LineupEvent& event) const noexcept;
    /// @brief Maps a device added, removed or changed.
    /// @param event The event.
    /// @return The record.
    [[nodiscard]] qvn_device_event of(const qvntuner::DeviceEvent& event) const noexcept;
    /// @brief Maps a change of the guide.
    /// @param event The event.
    /// @return The record.
    [[nodiscard]] qvn_guide_update_event of(const qvntuner::GuideUpdateEvent& event) const noexcept;
    /// @brief Maps a recording lease taken, released or expired.
    /// @param event The event.
    /// @return The record.
    [[nodiscard]] qvn_lease_event of(const qvntuner::LeaseEvent& event) const noexcept;
    /// @brief Maps a change of what holds a tuner.
    /// @param event The event.
    /// @return The record.
    [[nodiscard]] qvn_tuner_event of(const qvntuner::TunerEvent& event) const noexcept;
    /// @brief Maps the count of events lost.
    /// @param event The event.
    /// @return The record.
    [[nodiscard]] qvn_lagged_event of(const qvntuner::LaggedEvent& event) const noexcept;
    /// @brief Maps the end of a subscription.
    /// @param event The event.
    /// @return The record.
    [[nodiscard]] qvn_ended_event of(const qvntuner::EndedEvent& event) const noexcept;
};

} // namespace qvn::cabi