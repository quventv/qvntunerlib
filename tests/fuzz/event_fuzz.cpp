/// @file Fuzzes event sections with valid checksums.
#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include "../support/recording_diagnostics.hpp"
#include "../support/recording_telemetry.hpp"
#include "adapters/tsduck/tsduck_event_reader.hpp"
#include "application/guide_assembler.hpp"
#include "application/network_clock.hpp"
#include "tsDuckContext.h"
#include "tsOneShotPacketizer.h"
#include "tsSection.h"
#include "tsTSPacket.h"

/// @brief Runs one input of the fuzzer.
/// @param data The bytes of the input.
/// @param size The number of bytes.
/// @return Always 0.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size)
{
    const std::size_t payload = std::min<std::size_t>(size, 4000);
    const auto section = std::make_shared<ts::Section>(std::uint8_t(0x4E), true, std::uint16_t(1), std::uint8_t(1), true,
        std::uint8_t(0), std::uint8_t(0), data, payload, ts::PID(0x12));
    ts::DuckContext duck;
    ts::OneShotPacketizer packetizer(duck, 0x12);
    packetizer.addSection(section);
    ts::TSPacketVector packets;
    packetizer.getPackets(packets);

    qvn::testing::RecordingTelemetry telemetry;

    qvn::application::GuideStore store(64, telemetry);
    qvn::application::SignalBoard board(1);
    const qvn::application::CallableWallClock clock([] { return std::chrono::sys_seconds{}; });
    qvn::testing::RecordingDiagnostics diagnostics;
    qvn::application::NetworkClock network(clock, diagnostics);
    qvn::adapters::TsduckEventReader reader({.events = store, .signal = board, .time = network, .clock = clock, .diagnostics = diagnostics});
    for (const ts::TSPacket& packet : packets) {
        reader.read({packet.b, ts::PKT_SIZE});
    }
    // The same bytes as a time table, with no checksum.
    for (const std::uint8_t table : {std::uint8_t(0x70), std::uint8_t(0x73)}) {
        const auto time_section = std::make_shared<ts::Section>(table, false, data, std::min<std::size_t>(payload, 32), ts::PID(0x14));
        ts::OneShotPacketizer time_packetizer(duck, 0x14);
        time_packetizer.addSection(time_section);
        ts::TSPacketVector time_packets;
        time_packetizer.getPackets(time_packets);
        for (const ts::TSPacket& packet : time_packets) {
            reader.read({packet.b, ts::PKT_SIZE});
        }
    }
    static_cast<void>(network.read());
    // Whatever was kept is written out, text and instants included.
    const auto events = store.events();
    static_cast<void>(qvn::application::GuideAssembler().assemble(events));
    return 0;
}
