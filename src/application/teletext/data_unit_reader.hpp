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
    /// @brief The two kinds of data unit that carry teletext, as ETSI EN 301 775 names them.
    enum class UnitKind : std::uint8_t {
        /// @brief EBU Teletext non-subtitle data, unit id 0x02.
        teletext = 0x02,
        /// @brief EBU Teletext subtitle data, unit id 0x03.
        subtitle = 0x03,
    };

    /// @brief Gets the kind of teletext a data unit id names.
    /// @param id The data unit id.
    /// @return The kind, or nothing for a unit of another standard, which the reader skips.
    [[nodiscard]] static std::optional<UnitKind> kind_of(std::uint8_t id) noexcept;

    /// @brief Reads one data unit of teletext and hands its packet on.
    /// @param unit The bytes of the unit, after its id and length.
    /// @param kind What the unit id named.
    /// @param pts The time stamp of the PES packet.
    void read_unit(std::span<const std::uint8_t> unit, UnitKind kind, std::optional<std::uint64_t> pts);

    /// @brief Takes the packets.
    TeletextPacketSink& sink_;
    /// @brief Counts what was read.
    TeletextReadStats& stats_;
    /// @brief Decodes the address.
    Hamming84 nibbles_;
    /// @brief Turns the bytes of a unit around.
    BitReversal bits_;
};

} // namespace qvn::application::teletext
