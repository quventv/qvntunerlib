#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "application/device_directory.hpp"
#include "application/multiplex_sharing.hpp"
#include "application/stream_counters.hpp"
#include "application/stream_observer.hpp"

namespace qvn::application {

/// @brief Names what holds a tuner, as the usage reads it.
enum class TunerUseKind {
    /// @brief Nobody holds the tuner.
    free,
    /// @brief Viewers read a channel on it.
    viewing,
    /// @brief A recording holds it, whether or not viewers share it.
    recording,
    /// @brief A scan holds it.
    scanning,
    /// @brief The refresh of the guide holds it.
    refreshing,
    /// @brief A signal probe holds it.
    probing,
};

/// @brief What holds one tuner and what has passed through it.
struct TunerUsage {
    /// @brief The zero-based index of the tuner.
    std::size_t index = 0;
    /// @brief The position of the device the tuner is made on, when the backend says and the device was listed.
    std::optional<std::size_t> device{};
    /// @brief What holds it.
    TunerUseKind use = TunerUseKind::free;
    /// @brief The channel it serves.
    std::optional<std::uint32_t> channel{};
    /// @brief The viewers that share it.
    std::size_t viewers = 0;
    /// @brief The recordings that hold it.
    std::size_t leases = 0;
    /// @brief The bytes and the continuity errors of its current multiplex.
    StreamCounts counts{};
};

/// @brief Reads what holds each tuner from the sharing of the tuners and the activity of the receptions.
/// @details It asks the machine nothing: the device of a tuner is the one the directory knew at its last listing.
class TunerUsageReader final {
public:
    /// @brief Makes a reader over the parts of a session.
    /// @param sharing Who holds which tuner; it outlives the reader.
    /// @param activity What the receptions did; it outlives the reader.
    /// @param directory Which device a tuner is on; it outlives the reader.
    TunerUsageReader(const MultiplexSharing& sharing, const ReceptionActivitySource& activity, const DeviceDirectory& directory) noexcept
        : sharing_(sharing), activity_(activity), directory_(directory) {}

    /// @brief Reads the usage of every tuner.
    /// @return One entry for each tuner, in index order.
    [[nodiscard]] std::vector<TunerUsage> read() const;

private:
    const MultiplexSharing& sharing_;
    const ReceptionActivitySource& activity_;
    const DeviceDirectory& directory_;
};

} // namespace qvn::application
