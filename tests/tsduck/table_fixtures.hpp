#pragma once

#include <cstdint>
#include <initializer_list>
#include <vector>

#include "tsAbstractTable.h"
#include "tsDuckContext.h"
#include "tsOneShotPacketizer.h"
#include "tsTSPacket.h"

namespace qvn::testing {

/// @brief Appends the packets of tables, in order, to a transport stream held as bytes.
/// @param bytes The stream to extend.
/// @param pid The packet identifier that carries the tables; one packetizer keeps its continuity counters unbroken.
/// @param tables The tables to send, in order.
/// @param continuity The continuity counter of the first packet; a later call on the same packet identifier carries on from it.
inline void append_tables(std::vector<std::uint8_t>& bytes, ts::PID pid, std::initializer_list<const ts::AbstractTable*> tables,
    std::uint8_t continuity = 0)
{
    ts::DuckContext duck;
    ts::OneShotPacketizer packetizer(duck, pid);
    packetizer.setNextContinuityCounter(continuity);
    for (const ts::AbstractTable* table : tables) { packetizer.addTable(duck, *table); }
    ts::TSPacketVector packets;
    packetizer.getPackets(packets);
    for (const ts::TSPacket& packet : packets) { bytes.insert(bytes.end(), packet.b, packet.b + ts::PKT_SIZE); }
}

} // namespace qvn::testing
