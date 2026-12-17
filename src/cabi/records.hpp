#pragma once

#include <cstddef>
#include <optional>
#include <vector>

#include "qvntuner/guide.hpp"
#include "qvntuner/logo.hpp"
#include "qvntuner/scan_request.hpp"
#include "qvntuner/health.hpp"
#include "qvntuner/qvntuner.h"
#include "qvntuner/session.hpp"
#include "qvntuner/service.hpp"
#include "qvntuner/tuners.hpp"
#include "qvntuner/types.hpp"

namespace qvn::cabi {

/// @brief Turns the values of the C++ interface into the records of the C interface.
/// @details A text in a record points into the value it was made from, so the value must stay where it is for as long as the
/// record is used. Every record has its `struct_size` set.
class Records final {
public:
    /// @brief Maps a channel.
    /// @param channel The channel.
    /// @return The record, with the number of components its service holds.
    [[nodiscard]] qvn_channel of(const qvntuner::Channel& channel) const;

    /// @brief Maps a stream of a service.
    /// @param stream The stream.
    /// @return The record.
    [[nodiscard]] qvn_component of(const qvntuner::Stream& stream) const;

    /// @brief Maps where a scan stands.
    /// @param status The status.
    /// @return The record.
    [[nodiscard]] qvn_scan_status of(const qvntuner::ScanStatus& status) const;

    /// @brief Maps a plan of the plan table.
    /// @param plan The plan.
    /// @return The record.
    [[nodiscard]] qvn_plan_info of(const qvntuner::PlanInfo& plan) const;

    /// @brief Maps a carrier group of a scan.
    /// @param band The group.
    /// @return The record.
    [[nodiscard]] qvn_scan_band of(const qvntuner::ScanBand& band) const;

    /// @brief Maps a logo with its image.
    /// @param logo The logo; the record borrows its image.
    /// @return The record.
    [[nodiscard]] qvn_logo_info of(const qvntuner::Logo& logo) const;

    /// @brief Maps the channel of an entry of the guide.
    /// @param entry The entry.
    /// @return The record.
    [[nodiscard]] qvn_channel_guide of(const qvntuner::ChannelGuide& entry) const;

    /// @brief Maps an event of the guide.
    /// @param event The event.
    /// @return The record.
    [[nodiscard]] qvn_guide_event of(const qvntuner::GuideEvent& event) const;

    /// @brief Maps a rating of an event.
    /// @param rating The rating.
    /// @return The record.
    [[nodiscard]] qvn_guide_rating of(const qvntuner::GuideRating& rating) const;

    /// @brief Maps the comparison of the clocks.
    /// @param comparison The comparison, or nothing while no time table has been read.
    /// @return The record.
    [[nodiscard]] qvn_clock_comparison of(const std::optional<qvntuner::ClockComparison>& comparison) const;

    /// @brief Maps where a refresh of the guide stands.
    /// @param status The status.
    /// @return The record.
    [[nodiscard]] qvn_guide_refresh_status of(const qvntuner::GuideRefreshStatus& status) const;

    /// @brief Maps what a tuner measures.
    /// @param tuner The index of the tuner.
    /// @param reading The reading, or nothing when the tuner is not open.
    /// @return The record.
    [[nodiscard]] qvn_signal_reading of(std::size_t tuner, const std::optional<qvntuner::SignalReading>& reading) const;

    /// @brief Maps a device of the machine.
    /// @param device The device.
    /// @return The record, with the number of systems it receives.
    [[nodiscard]] qvn_device of(const qvntuner::Device& device) const;

    /// @brief Maps a lease the caller holds.
    /// @param lease The lease; its identifier is pointed into.
    /// @return The record.
    [[nodiscard]] qvn_lease_info of(const qvntuner::RecordingLease& lease) const;

    /// @brief Maps what holds a tuner.
    /// @param occupancy The occupancy.
    /// @return The record.
    [[nodiscard]] qvn_tuner of(const qvntuner::TunerOccupancy& occupancy) const;

    /// @brief Maps a recording lease that is held.
    /// @param lease The lease; its identifier is pointed into.
    /// @return The record.
    [[nodiscard]] qvn_lease_info of(const qvntuner::RecordingLeaseInfo& lease) const;

    /// @brief Maps how a session stands.
    /// @param health The health.
    /// @return The record.
    [[nodiscard]] qvn_health of(const qvntuner::Health& health) const;

    /// @brief Maps the streams of the service of a channel, in order.
    /// @param channel The channel.
    /// @return One record for each stream, none when the programme map was not read.
    [[nodiscard]] std::vector<qvn_component> components_of(const qvntuner::Channel& channel) const;
};

} // namespace qvn::cabi