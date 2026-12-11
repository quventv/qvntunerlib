#pragma once

#include <cstddef>
#include <optional>
#include <vector>

#include "qvntuner/events.hpp"
#include "qvntuner/guide.hpp"
#include "qvntuner/tuners.hpp"
#include "qvntuner/types.hpp"

namespace qvn::session {

/// @brief Tells how much a reading of the activity asks of the machine.
enum class ActivityDepth {
    /// @brief Reads what the session holds in memory and asks the machine for nothing.
    without_devices,
    /// @brief Also asks the machine for its devices, which enumerates them.
    with_devices,
};

/// @brief What a session shows at one instant, as far as events are concerned.
struct ActivitySnapshot {
    /// @brief Where the scan stands.
    qvntuner::ScanStatus scan{};
    /// @brief How the line-up came to be.
    qvntuner::LineupOrigin origin = qvntuner::LineupOrigin::empty;
    /// @brief The channels of the line-up.
    std::size_t channels = 0;
    /// @brief Where the refresh of the guide stands.
    qvntuner::GuideRefreshStatus refresh{};
    /// @brief What holds each tuner.
    std::vector<qvntuner::TunerOccupancy> tuners;
    /// @brief The devices with their states, or nothing when this snapshot did not ask the machine.
    std::optional<std::vector<qvntuner::Device>> devices;
};

/// @brief Turns the difference between two snapshots into the events of a session.
class ActivityDiff final {
public:
    /// @brief Compares two snapshots.
    /// @details A scan that started and ended between them reads as ended. A device is compared by its position, which does not
    /// change, and only when both snapshots hold the devices.
    /// @param before The earlier snapshot.
    /// @param after The later snapshot.
    /// @return The events, scan first, then line-up, guide, tuners and devices, in the order of their positions.
    [[nodiscard]] static std::vector<qvntuner::EventBody> between(const ActivitySnapshot& before, const ActivitySnapshot& after);
};

} // namespace qvn::session
