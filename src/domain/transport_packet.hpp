#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace qvn::domain {

/// @brief The size in bytes of an MPEG transport packet.
inline constexpr std::size_t transport_packet_size = 188;

/// @brief The first byte of every transport packet.
inline constexpr std::uint8_t transport_sync_byte = 0x47;

/// @brief The packet identifier that carries null packets.
inline constexpr std::uint16_t null_packet_pid = 0x1FFF;

/// @brief The scrambling of the payload of a transport packet.
enum class TransportScrambling : std::uint8_t {
    /// @brief The payload is not scrambled.
    clear = 0,
    /// @brief The value is reserved for the system.
    reserved = 1,
    /// @brief The payload is scrambled with the even control word.
    even_key = 2,
    /// @brief The payload is scrambled with the odd control word.
    odd_key = 3,
};

/// @brief What follows the four bytes of the header of a transport packet.
enum class AdaptationControl : std::uint8_t {
    /// @brief The value is reserved.
    reserved = 0,
    /// @brief The packet has a payload and no adaptation field.
    payload_only = 1,
    /// @brief The packet has an adaptation field and no payload.
    adaptation_only = 2,
    /// @brief The packet has an adaptation field followed by a payload.
    adaptation_and_payload = 3,
};

/// @brief The number of bytes of the header of a transport packet.
inline constexpr std::size_t transport_header_size = 4;

/// @brief The bits of the first of the two bytes of a packet identifier field that belong to the identifier; the three above are flags or reserved.
inline constexpr std::uint8_t pid_high_mask = 0x1F;

/// @brief The bits of the last header byte that count the packets of one identifier that carry a payload; the counter wraps at sixteen.
inline constexpr std::uint8_t continuity_counter_mask = 0x0F;

/// @brief The flag of the adaptation field that says the clock or the counter breaks here.
inline constexpr std::uint8_t adaptation_discontinuity_flag = 0x80;

/// @brief The flag of the adaptation field that says it carries a program clock reference.
inline constexpr std::uint8_t adaptation_pcr_flag = 0x10;

/// @brief The four-byte header of a transport packet, read once.
/// @details The header is read, never checked beyond the sync byte: a packet with a transport error or a reserved
/// adaptation control still has a header, and what to do with it is the choice of the reader. Where the payload starts is
/// asked of `payload_offset`, which answers for the shape of the packet and refuses what cannot be read.
class TransportPacketHeader final {
public:
    /// @brief Reads the header of a packet.
    /// @param packet One whole packet.
    /// @return The header, or nothing when the first byte is not the sync byte.
    [[nodiscard]] static std::optional<TransportPacketHeader> parse(std::span<const std::uint8_t, transport_packet_size> packet) noexcept
    {
        if (packet[0] != transport_sync_byte) { return std::nullopt; }
        return TransportPacketHeader(packet[1], packet[2], packet[3]);
    }

    /// @brief Tells whether a demodulator flagged the packet as one it could not correct.
    /// @return True when the transport error indicator is set.
    [[nodiscard]] bool transport_error() const noexcept { return (second_ & error_flag) != 0; }

    /// @brief Tells whether a payload unit, a PES packet or a section, starts in this packet.
    /// @return True when the payload unit start indicator is set.
    [[nodiscard]] bool payload_unit_start() const noexcept { return (second_ & unit_start_flag) != 0; }

    /// @brief Tells whether the packet has priority over others of the same stream.
    /// @return True when the transport priority bit is set.
    [[nodiscard]] bool transport_priority() const noexcept { return (second_ & priority_flag) != 0; }

    /// @brief Gets the packet identifier.
    /// @return The thirteen bits of the identifier.
    [[nodiscard]] std::uint16_t pid() const noexcept { return static_cast<std::uint16_t>(((second_ & pid_high_mask) << 8) | third_); }

    /// @brief Gets how the payload is scrambled.
    /// @return The scrambling.
    [[nodiscard]] TransportScrambling scrambling() const noexcept { return static_cast<TransportScrambling>((fourth_ >> scrambling_shift) & two_bits); }

    /// @brief Gets what follows the header.
    /// @return The adaptation control.
    [[nodiscard]] AdaptationControl adaptation_control() const noexcept { return static_cast<AdaptationControl>((fourth_ >> adaptation_shift) & two_bits); }

    /// @brief Gets the counter of the packets of this identifier that carry a payload.
    /// @return A number from 0 to 15.
    [[nodiscard]] std::uint8_t continuity_counter() const noexcept { return fourth_ & continuity_counter_mask; }

    /// @brief Tells whether the packet has an adaptation field.
    /// @return True when it has.
    [[nodiscard]] bool has_adaptation_field() const noexcept
    {
        const auto control = adaptation_control();
        return control == AdaptationControl::adaptation_only || control == AdaptationControl::adaptation_and_payload;
    }

    /// @brief Tells whether the packet carries a payload.
    /// @return True when it does.
    [[nodiscard]] bool has_payload() const noexcept
    {
        const auto control = adaptation_control();
        return control == AdaptationControl::payload_only || control == AdaptationControl::adaptation_and_payload;
    }

    /// @brief Tells whether the adaptation field says the counter or the clock breaks in this packet.
    /// @param packet The same packet the header was read from.
    /// @return True when the packet has an adaptation field of at least one byte and its discontinuity flag is set.
    [[nodiscard]] bool announces_discontinuity(std::span<const std::uint8_t, transport_packet_size> packet) const noexcept
    {
        return has_adaptation_field() && packet[transport_header_size] > 0 && (packet[transport_header_size + 1] & adaptation_discontinuity_flag) != 0;
    }

    /// @brief Finds where the payload starts.
    /// @param packet The same packet the header was read from.
    /// @return The offset of the first payload byte, from 4 to 187, or nothing when the packet has no payload, its adaptation
    /// control is reserved, or its adaptation field runs past the end of the packet.
    [[nodiscard]] std::optional<std::size_t> payload_offset(std::span<const std::uint8_t, transport_packet_size> packet) const noexcept
    {
        if (!has_payload()) { return std::nullopt; }
        if (!has_adaptation_field()) { return transport_header_size; }
        const std::size_t start = transport_header_size + adaptation_length_size + packet[transport_header_size];
        if (start >= transport_packet_size) { return std::nullopt; }
        return start;
    }

private:
    /// @brief The flag of the transport error indicator, in the second byte.
    static constexpr std::uint8_t error_flag = 0x80;
    /// @brief The flag of the payload unit start indicator, in the second byte.
    static constexpr std::uint8_t unit_start_flag = 0x40;
    /// @brief The flag of the transport priority, in the second byte.
    static constexpr std::uint8_t priority_flag = 0x20;
    /// @brief The mask of a field of two bits.
    static constexpr std::uint8_t two_bits = 0x03;
    /// @brief Where the scrambling control starts in the fourth byte.
    static constexpr unsigned scrambling_shift = 6;
    /// @brief Where the adaptation field control starts in the fourth byte.
    static constexpr unsigned adaptation_shift = 4;
    /// @brief The bytes that hold the length of the adaptation field.
    static constexpr std::size_t adaptation_length_size = 1;

    /// @brief Holds the three bytes that follow the sync byte.
    /// @param second The second byte.
    /// @param third The third byte.
    /// @param fourth The fourth byte.
    TransportPacketHeader(std::uint8_t second, std::uint8_t third, std::uint8_t fourth) noexcept : second_(second), third_(third), fourth_(fourth) {}

    /// @brief The second byte: the flags and the high bits of the identifier.
    std::uint8_t second_;
    /// @brief The third byte: the low bits of the identifier.
    std::uint8_t third_;
    /// @brief The fourth byte: the scrambling, the adaptation control and the counter.
    std::uint8_t fourth_;
};

} // namespace qvn::domain
