#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <utility>
#include <vector>

#include "application/band_plan_error.hpp"
#include "domain/frequency.hpp"

namespace qvn::application {

/// @brief Describes a run of equally wide channels that follow one another.
struct ChannelBlock {
    /// @brief The centre frequency of the first channel, in hertz.
    std::uint64_t first_hertz;
    /// @brief The width of each channel, in hertz.
    std::uint32_t width_hertz;
    /// @brief The number of channels in the run.
    std::uint32_t channels;

    /// @brief Compares two blocks field by field.
    /// @param left The first block.
    /// @param right The second block.
    /// @return `true` if every field is equal; otherwise, `false`.
    [[nodiscard]] friend bool operator==(const ChannelBlock&, const ChannelBlock&) noexcept = default;
};

/// @brief Represents one channel of a grid.
struct GridChannel {
    /// @brief The centre frequency.
    domain::Frequency frequency;
    /// @brief The channel width in hertz.
    std::uint32_t width_hertz;
};

/// @brief Holds the channels a broadcast band is cut into, checked once when it is made.
class ChannelGrid final {
public:
    /// @brief The most blocks a grid takes.
    static constexpr std::size_t max_blocks = 16;
    /// @brief The most channels a grid holds in all.
    static constexpr std::size_t max_channels = 1024;
    /// @brief The narrowest channel, the 1.7 MHz of DVB-T2.
    static constexpr std::uint32_t min_width_hertz = 1'700'000;
    /// @brief The widest channel, the 10 MHz of DVB-T2.
    static constexpr std::uint32_t max_width_hertz = 10'000'000;

    /// @brief Makes a grid from its blocks.
    /// @param blocks The blocks, in the order their channels are asked.
    /// @return The grid, or `BandPlanError::range` when there is no block, a limit above is passed, or a channel lies
    /// outside the broadcast frequencies.
    [[nodiscard]] static std::expected<ChannelGrid, BandPlanError> make(std::span<const ChannelBlock> blocks);

    /// @brief Gets the channels, block by block, lowest first within a block.
    /// @return The channels, valid while the grid lives.
    [[nodiscard]] std::span<const GridChannel> channels() const noexcept { return channels_; }

private:
    /// @brief Holds the channels of a grid already checked.
    /// @param channels The channels, block by block.
    explicit ChannelGrid(std::vector<GridChannel> channels) noexcept : channels_(std::move(channels)) {}

    std::vector<GridChannel> channels_;
};

} // namespace qvn::application
