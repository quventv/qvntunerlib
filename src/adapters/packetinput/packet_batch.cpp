#include "adapters/packetinput/packet_batch.hpp"

#include "domain/transport_packet.hpp"

namespace qvn::adapters {

bool PacketBatch::aligned(std::span<const std::uint8_t> bytes) const noexcept
{
    using domain::transport_packet_size;
    if (bytes.size() % transport_packet_size != 0) {
        return false;
    }
    for (std::size_t at = 0; at < bytes.size(); at += transport_packet_size) {
        if (bytes[at] != domain::transport_sync_byte) {
            return false;
        }
    }
    return true;
}

} // namespace qvn::adapters
