#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace qvn::application::teletext {

/// @brief Holds one teletext packet as the data unit of a PES packet carried it: its address and its 40 coded bytes.
/// @details The bytes are in the order the teletext line transmits them, least significant bit first, so the error
/// correcting codes can read them as they stand. Nothing in them has been decoded.
struct TeletextPacket {
    /// @brief The number of bytes of the data block of a packet.
    static constexpr std::size_t data_size = 40;

    /// @brief The magazine, 1 to 8.
    std::uint8_t magazine;
    /// @brief The packet address, 0 to 31: row 0 is a page header, rows 1 to 24 are text, higher rows are other data.
    std::uint8_t row;
    /// @brief Whether the data unit was marked as holding subtitles.
    bool subtitle;
    /// @brief The data block.
    std::array<std::uint8_t, data_size> data;
    /// @brief The presentation time stamp of the PES packet that carried the packet, in 90 kHz ticks of 33 bits, when it had one.
    std::optional<std::uint64_t> pts;

    /// @brief Compares two packets.
    /// @param left The first packet.
    /// @param right The second packet.
    /// @return `true` if every field is equal.
    [[nodiscard]] friend bool operator==(const TeletextPacket& left, const TeletextPacket& right) noexcept = default;
};

/// @brief Receives the packets a reader finds, in the order of the stream.
class TeletextPacketSink {
public:
    virtual ~TeletextPacketSink() = default;

    /// @brief Takes one packet.
    /// @param packet The packet, valid during the call.
    virtual void packet(const TeletextPacket& packet) = 0;

protected:
    TeletextPacketSink() = default;
    TeletextPacketSink(const TeletextPacketSink&) = default;
    TeletextPacketSink& operator=(const TeletextPacketSink&) = default;
};

/// @brief Counts what a reader read and what it could not, for the caller to report.
struct TeletextReadStats {
    /// @brief The transport packets taken in.
    std::uint64_t transport_packets = 0;
    /// @brief The transport packets that were not 188 bytes, did not start with the sync byte or had an impossible layout.
    std::uint64_t malformed_transport_packets = 0;
    /// @brief The transport packets that carried another PID than the reader's.
    std::uint64_t foreign_transport_packets = 0;
    /// @brief The transport packets that were marked as having an error.
    std::uint64_t errored_transport_packets = 0;
    /// @brief The transport packets whose scrambling control was not zero; their payload is not read.
    std::uint64_t scrambled_transport_packets = 0;
    /// @brief The gaps of the continuity counter, each of which drops the PES packet in progress.
    std::uint64_t continuity_gaps = 0;
    /// @brief The PES packets that were handed to the data unit reader.
    std::uint64_t pes_packets = 0;
    /// @brief The PES packets dropped for a bad header, a wrong stream id or a size over the limit.
    std::uint64_t rejected_pes_packets = 0;
    /// @brief The PES packets that ended before their stated length.
    std::uint64_t truncated_pes_packets = 0;
    /// @brief The PES packets whose first byte was not an EBU data identifier.
    std::uint64_t foreign_data_identifiers = 0;
    /// @brief The data units of teletext found.
    std::uint64_t data_units = 0;
    /// @brief The data units of teletext with a wrong length or framing code.
    std::uint64_t malformed_data_units = 0;
    /// @brief The data units whose magazine and packet address could not be read.
    std::uint64_t unreadable_addresses = 0;
    /// @brief The packets handed to the sink.
    std::uint64_t packets = 0;
};

} // namespace qvn::application::teletext
