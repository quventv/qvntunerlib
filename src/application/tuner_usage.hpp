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

/// @brief Tells what holds each tuner.
class TunerUsageSource {
public:
    /// @brief Destroys the source.
    virtual ~TunerUsageSource() = default;

    /// @brief Reads the usage of every tuner.
    /// @return One entry for each tuner, in index order.
    [[nodiscard]] virtual std::vector<TunerUsage> read() const = 0;

protected:
    /// @brief Only a derived class makes a source.
    TunerUsageSource() = default;
    /// @brief Makes a source as a copy of another, for a derived class.
    /// @param other The source to copy.
    TunerUsageSource(const TunerUsageSource& other) = default;
    /// @brief Copies another source into this one, for a derived class.
    /// @param other The source to copy.
    /// @return This source.
    TunerUsageSource& operator=(const TunerUsageSource& other) = default;
};

/// @brief Reads what holds each tuner from the sharing of the tuners and the activity of the receptions.
/// @details It asks the machine only when the directory was never listed, once: the device of a tuner is the one the directory knew at
/// its last listing, so a reading made before anyone asked for the devices still names them. The holders and the activity are read one
/// after the other, not as one picture, so a tuner may appear held by a lease whose reception has just ended.
class TunerUsageReader final : public TunerUsageSource {
public:
    /// @brief Makes a reader over the parts of a session.
    /// @param sharing Who holds which tuner; it outlives the reader.
    /// @param activity What the receptions did; it outlives the reader.
    /// @param directory Which device a tuner is on; it outlives the reader.
    TunerUsageReader(const MultiplexSharing& sharing, const ReceptionActivitySource& activity, const DeviceDirectory& directory) noexcept
        : sharing_(sharing), activity_(activity), directory_(directory) {}

    /// @inheritdoc
    [[nodiscard]] std::vector<TunerUsage> read() const override;

private:
    /// @brief Who holds which tuner.
    const MultiplexSharing& sharing_;
    /// @brief What the receptions did.
    const ReceptionActivitySource& activity_;
    /// @brief Which device a tuner is on.
    const DeviceDirectory& directory_;
};

} // namespace qvn::application
