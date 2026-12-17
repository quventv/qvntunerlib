#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "application/teletext/data_unit_reader.hpp"
#include "domain/transport_packet.hpp"

namespace qvn::application::teletext {

/// @brief Assembles the PES packets of one teletext PID out of transport packets and hands their data units to a reader.
/// @details The reader takes whole transport packets already filtered by PID, in stream order, and follows the
/// continuity counter: a gap drops the PES packet in progress and the next payload unit start begins a new one. A PES
/// packet is handed over as soon as its stated length is reached, or, when it states none, when the next one starts or
/// `flush` is called. Only private stream 1 (stream id 0xBD) is read. A PES packet that grows past `max_pes_size` is
/// dropped. Nothing is read outside the packet it is given.
class TeletextPesReader final {
public:
    /// @brief The most bytes one PES packet may take: its header and the 65535 bytes its length field can state.
    static constexpr std::size_t max_pes_size = 65535 + 6;

    /// @brief Makes a reader of one PID.
    /// @param pid The PID, 13 bits.
    /// @param sink Takes the packets; it must outlive the reader.
    /// @param stats Counts what was read; it must outlive the reader.
    /// @details Precondition: the PID fits 13 bits.
    TeletextPesReader(std::uint16_t pid, TeletextPacketSink& sink, TeletextReadStats& stats);

    /// @brief Takes in one transport packet.
    /// @param packet The packet; any size other than a transport packet is counted and refused.
    void feed(std::span<const std::uint8_t> packet);

    /// @brief Hands over the PES packet in progress, as when the stream ends.
    void flush();

private:
    /// @brief Reads the header of a transport packet, counting one that is malformed.
    /// @param packet The bytes.
    /// @return The header, or nothing.
    [[nodiscard]] std::optional<domain::TransportPacketHeader> read_header(std::span<const std::uint8_t> packet);

    /// @brief Tells whether a packet is one of this PID that can be read, counting each kind that cannot.
    /// @param header The header.
    /// @return True for a packet of the PID, with no error and not scrambled.
    [[nodiscard]] bool admits(const domain::TransportPacketHeader& header);

    /// @brief Counts a packet that breaks the PES packet in progress and drops it.
    /// @param counter The count to increase.
    /// @return False.
    [[nodiscard]] bool interrupted_by(std::uint64_t& counter);

    /// @brief Finds where the payload of a packet starts.
    /// @param header The header.
    /// @param packet The packet.
    /// @return The offset, or nothing when the packet has no payload or a layout that is not possible.
    [[nodiscard]] std::optional<std::size_t> payload_offset(const domain::TransportPacketHeader& header, std::span<const std::uint8_t, domain::transport_packet_size> packet);

    /// @brief Follows the continuity counter, dropping the PES packet in progress at a gap.
    /// @param header The header.
    /// @param packet The packet.
    /// @return False for a repeat of the packet before, which is ignored.
    [[nodiscard]] bool continues(const domain::TransportPacketHeader& header, std::span<const std::uint8_t, domain::transport_packet_size> packet);

    /// @brief Adds a payload to the PES packet in progress, dropping it when it grows past the limit.
    /// @param payload The payload.
    void append(std::span<const std::uint8_t> payload);

    /// @brief Hands over the PES packet in progress once it holds the length it states.
    void complete_if_stated();

    /// @brief Hands over the PES packet in progress, if any.
    void finish();

    /// @brief Forgets the PES packet in progress.
    void drop() noexcept;

    /// @brief Checks a whole PES packet and hands its data units on.
    /// @param pes The bytes.
    void process(std::span<const std::uint8_t> pes);

    /// @brief The PID the reader takes.
    std::uint16_t pid_;
    /// @brief Counts what was read.
    TeletextReadStats& stats_;
    /// @brief Reads the data units of each PES packet.
    TeletextDataUnitReader units_;
    /// @brief The bytes of the PES packet in progress.
    std::vector<std::uint8_t> pes_;
    /// @brief Whether a PES packet is in progress.
    bool collecting_ = false;
    /// @brief The continuity counter of the last packet.
    std::optional<std::uint8_t> last_counter_;
};

} // namespace qvn::application::teletext
