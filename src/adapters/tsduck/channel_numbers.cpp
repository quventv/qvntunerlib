#include "adapters/tsduck/channel_numbers.hpp"

#include <algorithm>
#include <array>

#include "tsDescriptor.h"
#include "tsNIT.h"

namespace qvn::adapters {

namespace {

constexpr std::uint8_t channel_number_tag = 0x83;
/// @brief The private data specifiers that give descriptor 0x83 its meaning: EACEM, NorDig and UK DTG.
constexpr std::array<std::uint32_t, 3> channel_number_specifiers{0x00000028U, 0x00000029U, 0x0000233AU};
/// @brief The bit of the second byte of an entry that marks the service visible.
constexpr std::uint8_t visible_service_flag = 0x80;

} // namespace

void ChannelNumbers::read(const ts::NIT& table)
{
    if (!table.isValid()) {
        return;
    }
    for (const auto& [stream, transport] : table.transports) {
        for (std::size_t at = 0; at < transport.descs.count(); ++at) {
            const ts::Descriptor& descriptor = transport.descs[at];
            if (descriptor.tag() != channel_number_tag ||
                !std::ranges::contains(channel_number_specifiers, static_cast<std::uint32_t>(transport.descs.privateDataSpecifier(at)))) {
                continue;
            }
            const std::uint8_t* const body = descriptor.payload();
            for (std::size_t entry = 0; entry + 4 <= descriptor.payloadSize(); entry += 4) {
                const auto service = static_cast<std::uint16_t>((body[entry] << 8) | body[entry + 1]);
                const Key key{stream.original_network_id, stream.transport_stream_id, service};
                if ((body[entry + 2] & visible_service_flag) == 0) {
                    hidden_.insert(key);
                    continue;
                }
                numbers_[key] = ((body[entry + 2] & 0x03) << 8) | body[entry + 3];
            }
        }
    }
    seen_ = true;
}

std::optional<int> ChannelNumbers::number_of(std::uint16_t original_network, std::uint16_t transport_stream, std::uint16_t service) const
{
    const auto found = numbers_.find({original_network, transport_stream, service});
    if (found == numbers_.end()) { return std::nullopt; }
    return found->second;
}

bool ChannelNumbers::hidden(std::uint16_t original_network, std::uint16_t transport_stream, std::uint16_t service) const
{
    const Key key{original_network, transport_stream, service};
    return hidden_.contains(key) && !numbers_.contains(key);
}

} // namespace qvn::adapters
