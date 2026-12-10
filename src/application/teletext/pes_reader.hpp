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
    /// @exception std::invalid_argument The PID does not fit 13 bits.
    TeletextPesReader(std::uint16_t pid, TeletextPacketSink& sink, TeletextReadStats& stats);

    /// @brief Takes in one transport packet.
    /// @param packet The packet; any size other than a transport packet is counted and refused.
    void feed(std::span<const std::uint8_t> packet);

    /// @brief Hands over the PES packet in progress, as when the stream ends.
    void flush();

private:
    [[nodiscard]] std::optional<domain::TransportPacketHeader> read_header(std::span<const std::uint8_t> packet);
    [[nodiscard]] bool admits(const domain::TransportPacketHeader& header);
    [[nodiscard]] bool interrupted_by(std::uint64_t& counter);
    [[nodiscard]] std::optional<std::size_t> payload_offset(const domain::TransportPacketHeader& header, std::span<const std::uint8_t, domain::transport_packet_size> packet);
    [[nodiscard]] bool continues(const domain::TransportPacketHeader& header, std::span<const std::uint8_t, domain::transport_packet_size> packet);
    void append(std::span<const std::uint8_t> payload);
    void complete_if_stated();
    void finish();
    void drop() noexcept;
    void process(std::span<const std::uint8_t> pes);

    std::uint16_t pid_;
    TeletextReadStats& stats_;
    TeletextDataUnitReader units_;
    std::vector<std::uint8_t> pes_;
    bool collecting_ = false;
    std::optional<std::uint8_t> last_counter_;
};

} // namespace qvn::application::teletext
