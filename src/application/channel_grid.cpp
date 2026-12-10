#include "application/channel_grid.hpp"

namespace qvn::application {

std::expected<ChannelGrid, BandPlanError> ChannelGrid::make(std::span<const ChannelBlock> blocks)
{
    if (blocks.empty() || blocks.size() > max_blocks) { return std::unexpected(BandPlanError::range); }
    std::vector<GridChannel> channels;
    for (const auto& block : blocks) {
        if (block.channels == 0 || block.width_hertz < min_width_hertz || block.width_hertz > max_width_hertz ||
            block.channels > max_channels - channels.size()) {
            return std::unexpected(BandPlanError::range);
        }
        // Bounding the first channel keeps the sum below from wrapping.
        if (block.first_hertz > domain::Frequency::highest_hertz) { return std::unexpected(BandPlanError::range); }
        for (std::uint32_t at = 0; at < block.channels; ++at) {
            const auto frequency = domain::Frequency::from_hertz(block.first_hertz + std::uint64_t(at) * block.width_hertz);
            if (!frequency) { return std::unexpected(BandPlanError::range); }
            channels.push_back({*frequency, block.width_hertz});
        }
    }
    return ChannelGrid(std::move(channels));
}

} // namespace qvn::application
