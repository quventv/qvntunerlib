#pragma once

#include <cstdint>
#include <optional>
#include <span>

#include "application/teletext/bit_reversal.hpp"
#include "application/teletext/hamming.hpp"
#include "application/teletext/teletext_packet.hpp"

namespace qvn::application::teletext {

/// @brief Reads the data units of EBU teletext out of the data of a PES packet (ETSI EN 301 775, clause 4).
/// @details The data of a PES packet starts with a data identifier from 0x10 to 0x1F, then holds data units, each a
/// unit id, a length and that many bytes. Units of teletext (ids 0x02 and 0x03) are 44 bytes: a byte of field and line,
/// the framing code 0xE4, two bytes of magazine and packet address, and the 40 bytes of the packet. Every other unit
/// is skipped by its length. No byte past the span is read: a unit that claims more than is left ends the read.
class TeletextDataUnitReader final {
public:
    /// @brief Makes a reader.
    /// @param sink Takes the packets; it must outlive the reader.
    /// @param stats Counts what was read; it must outlive the reader.
    TeletextDataUnitReader(TeletextPacketSink& sink, TeletextReadStats& stats) noexcept : sink_(sink), stats_(stats) {}

    /// @brief Reads the data units of one PES packet that has no time stamp.
    /// @param data The PES packet data, from the data identifier on.
    void read(std::span<const std::uint8_t> data);

    /// @brief Reads the data units of one PES packet.
    /// @param data The PES packet data, from the data identifier on.
    /// @param pts The presentation time stamp of the PES packet, given to every packet read from it.
    void read(std::span<const std::uint8_t> data, std::optional<std::uint64_t> pts);

private:
    void read_unit(std::span<const std::uint8_t> unit, bool subtitle, std::optional<std::uint64_t> pts);

    TeletextPacketSink& sink_;
    TeletextReadStats& stats_;
    Hamming84 nibbles_;
    BitReversal bits_;
};

} // namespace qvn::application::teletext
