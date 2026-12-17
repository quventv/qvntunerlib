/// @file Fuzzes descriptor loops and programme maps with valid checksums.
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>

#include "adapters/tsduck/event_descriptor_reader.hpp"
#include "adapters/tsduck/service_details_reader.hpp"
#include "adapters/tsduck/stream_component_reader.hpp"
#include "tsDuckContext.h"
#include "tsOneShotPacketizer.h"
#include "tsPAT.h"
#include "tsSection.h"
#include "tsTSPacket.h"

namespace {

/// @brief The packet identifier of the programme map.
constexpr ts::PID map_pid = 0x100;

/// @brief Feeds packets to the programmes.
/// @param programmes The programmes.
/// @param packets The packets.
void feed(qvn::adapters::ServiceProgrammes& programmes, ts::TSPacketVector& packets)
{
    for (const ts::TSPacket& packet : packets) { programmes.feed(packet); }
}

} // namespace

/// @brief Runs one input of the fuzzer.
/// @param data The bytes of the input.
/// @param size The number of bytes.
/// @return Always 0.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size)
{
    if (size == 0) { return 0; }
    const std::size_t payload = std::min<std::size_t>(size, 4000);

    // Bytes as a descriptor loop after a stream type.
    const auto split = qvn::adapters::split_descriptors({data + 1, payload - 1});
    const qvn::adapters::StreamComponentReader reader;
    static_cast<void>(reader.read({map_pid, data[0], split.descriptors}));
    static_cast<void>(reader.announces_conditional_access(split.descriptors));
    const qvn::adapters::EventDescriptorReader events([](std::span<const std::uint8_t> bytes) { return std::string(bytes.begin(), bytes.end()); });
    static_cast<void>(events.read(split.descriptors));

    // Bytes as the body of a listed programme map.
    ts::DuckContext duck;
    ts::PAT association(1, true, 1, ts::PID_NIT);
    association.pmts[1] = map_pid;
    ts::OneShotPacketizer pat_packetizer(duck, ts::PID_PAT);
    pat_packetizer.addTable(duck, association);
    ts::TSPacketVector pat_packets;
    pat_packetizer.getPackets(pat_packets);

    const auto section = std::make_shared<ts::Section>(std::uint8_t(0x02), false, std::uint16_t(1), std::uint8_t(1), true,
        std::uint8_t(0), std::uint8_t(0), data, payload, map_pid);
    ts::OneShotPacketizer map_packetizer(duck, map_pid);
    map_packetizer.addSection(section);
    ts::TSPacketVector map_packets;
    map_packetizer.getPackets(map_packets);

    qvn::adapters::ServiceProgrammes programmes(duck);
    feed(programmes, pat_packets);
    feed(programmes, map_packets);
    static_cast<void>(qvn::adapters::ServiceDetailsReader().read(duck, nullptr, &programmes));
    return 0;
}
