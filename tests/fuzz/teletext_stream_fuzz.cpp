/// @file Fuzzes the readers of teletext data units and of transport packets.
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <span>

#include "application/teletext/pes_reader.hpp"

namespace {

/// @brief Stops the run when a packet it is given is out of range.
class CountingSink final : public qvn::application::teletext::TeletextPacketSink {
public:
    /// @inheritdoc
    void packet(const qvn::application::teletext::TeletextPacket& found) override
    {
        if (found.magazine < 1 || found.magazine > 8 || found.row > 31) { std::abort(); }
    }
};

} // namespace

/// @brief Runs one input of the fuzzer.
/// @param data The bytes of the input.
/// @param size The number of bytes.
/// @return Always 0.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size)
{
    using qvn::application::teletext::TeletextDataUnitReader;
    using qvn::application::teletext::TeletextPesReader;
    using qvn::application::teletext::TeletextReadStats;
    if (size == 0) { return 0; }
    CountingSink sink;
    TeletextReadStats stats;
    const std::span<const std::uint8_t> input(data + 1, size - 1);
    if ((data[0] & 1U) == 0) {
        TeletextDataUnitReader(sink, stats).read(input);
        return 0;
    }
    constexpr std::uint16_t pid = 0x0123;
    TeletextPesReader reader(pid, sink, stats);
    for (std::size_t at = 0; at + qvn::domain::transport_packet_size <= input.size(); at += qvn::domain::transport_packet_size) {
        std::array<std::uint8_t, qvn::domain::transport_packet_size> packet{};
        std::copy_n(input.begin() + static_cast<std::ptrdiff_t>(at), packet.size(), packet.begin());
        packet[0] = 0x47;
        packet[1] = static_cast<std::uint8_t>((packet[1] & 0xE0U) | (pid >> 8));
        packet[2] = static_cast<std::uint8_t>(pid & 0xFFU);
        reader.feed(packet);
    }
    reader.feed(input.first(std::min<std::size_t>(input.size(), 100)));
    reader.flush();
    return 0;
}