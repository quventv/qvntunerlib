#include "application/teletext/pes_reader.hpp"

#include <algorithm>

#include "domain/packet_id.hpp"
#include "domain/contract.hpp"

namespace qvn::application::teletext {

namespace {

/// @brief The stream id of private stream 1, which carries EBU data.
constexpr std::uint8_t private_stream_1 = 0xBD;
/// @brief The bytes of a PES packet before the bytes its length counts.
constexpr std::size_t pes_prefix_size = 6;
/// @brief The bytes of the fixed part of the header of a PES packet.
constexpr std::size_t pes_fixed_header_size = 9;
/// @brief The bytes of a time stamp.
constexpr std::size_t pts_size = 5;
/// @brief The bits of the byte of flags that hold the marker.
constexpr std::uint8_t marker_mask = 0xC0;
/// @brief The value of the marker bits.
constexpr std::uint8_t marker_bits = 0x80;
/// @brief The flag that says the header carries a presentation time stamp.
constexpr std::uint8_t pts_flag = 0x80;

/// @brief Reads a presentation time stamp of 33 bits from its five bytes (ISO/IEC 13818-1, clause 2.4.3.7).
/// @param bytes The five bytes: marker 0010 (0011 when a decoding time stamp follows), bits 32 to 30, a marker bit, bits 29 to 15, a marker bit, bits 14 to 0, a marker bit.
/// @return The time stamp, or nothing when a marker is wrong.
std::optional<std::uint64_t> read_pts(std::span<const std::uint8_t> bytes) noexcept
{
    if (bytes.size() < pts_size || (bytes[0] & 0xE1U) != 0x21U || (bytes[2] & 1U) == 0 || (bytes[4] & 1U) == 0) { return std::nullopt; }
    const std::uint64_t high = (std::uint64_t{bytes[0]} >> 1U) & 7U;
    const std::uint64_t middle = std::uint64_t{bytes[2]} >> 1U;
    const std::uint64_t low = std::uint64_t{bytes[4]} >> 1U;
    return (high << 30) | (std::uint64_t{bytes[1]} << 22) | (middle << 15) | (std::uint64_t{bytes[3]} << 7) | low;
}

} // namespace

TeletextPesReader::TeletextPesReader(std::uint16_t pid, TeletextPacketSink& sink, TeletextReadStats& stats)
    : pid_(pid), stats_(stats), units_(sink, stats)
{
    QVN_EXPECTS(pid < domain::PacketId::limit);
}

void TeletextPesReader::feed(std::span<const std::uint8_t> packet)
{
    ++stats_.transport_packets;
    const auto header = read_header(packet);
    if (!header || !admits(*header)) { return; }
    const std::span<const std::uint8_t, domain::transport_packet_size> whole(packet);
    const auto payload_at = payload_offset(*header, whole);
    if (!payload_at.has_value() || !continues(*header, whole)) { return; }
    if (header->payload_unit_start()) {
        finish();
        collecting_ = true;
    }
    if (collecting_) { append(packet.subspan(*payload_at)); }
}

std::optional<domain::TransportPacketHeader> TeletextPesReader::read_header(std::span<const std::uint8_t> packet)
{
    auto header = packet.size() == domain::transport_packet_size
                      ? domain::TransportPacketHeader::parse(std::span<const std::uint8_t, domain::transport_packet_size>(packet))
                      : std::nullopt;
    if (!header) { ++stats_.malformed_transport_packets; }
    return header;
}

bool TeletextPesReader::admits(const domain::TransportPacketHeader& header)
{
    if (header.pid() != pid_) {
        ++stats_.foreign_transport_packets;
        return false;
    }
    if (header.transport_error()) { return interrupted_by(stats_.errored_transport_packets); }
    // A scrambled payload is ciphertext, not teletext.
    if (header.scrambling() != domain::TransportScrambling::clear) { return interrupted_by(stats_.scrambled_transport_packets); }
    return true;
}

bool TeletextPesReader::interrupted_by(std::uint64_t& counter)
{
    ++counter;
    drop();
    last_counter_.reset();
    return false;
}

std::optional<std::size_t> TeletextPesReader::payload_offset(const domain::TransportPacketHeader& header,
    std::span<const std::uint8_t, domain::transport_packet_size> packet)
{
    if (header.adaptation_control() == domain::AdaptationControl::reserved) {
        ++stats_.malformed_transport_packets;
        return std::nullopt;
    }
    const auto at = header.payload_offset(packet);
    if (!at.has_value() && header.has_payload()) {
        ++stats_.malformed_transport_packets;
        drop();
    }
    return at;
}

bool TeletextPesReader::continues(const domain::TransportPacketHeader& header, std::span<const std::uint8_t, domain::transport_packet_size> packet)
{
    const std::uint8_t counter = header.continuity_counter();
    const bool announced = header.announces_discontinuity(packet);
    if (last_counter_.has_value() && !announced) {
        if (counter == *last_counter_) { return false; }
        if (counter != ((*last_counter_ + 1U) & domain::continuity_counter_mask)) {
            ++stats_.continuity_gaps;
            drop();
        }
    }
    last_counter_ = counter;
    return true;
}

void TeletextPesReader::flush()
{
    finish();
}

void TeletextPesReader::append(std::span<const std::uint8_t> payload)
{
    if (pes_.size() + payload.size() > max_pes_size) {
        ++stats_.rejected_pes_packets;
        drop();
        return;
    }
    pes_.insert(pes_.end(), payload.begin(), payload.end());
    complete_if_stated();
}

void TeletextPesReader::complete_if_stated()
{
    if (pes_.size() < pes_prefix_size) { return; }
    const std::size_t stated = (std::size_t{pes_[4]} << 8) | pes_[5];
    if (stated != 0 && pes_.size() >= pes_prefix_size + stated) {
        pes_.resize(pes_prefix_size + stated);
        finish();
    }
}

void TeletextPesReader::finish()
{
    if (!collecting_) { return; }
    process(pes_);
    drop();
}

void TeletextPesReader::drop() noexcept
{
    pes_.clear();
    collecting_ = false;
}

void TeletextPesReader::process(std::span<const std::uint8_t> pes)
{
    if (pes.size() < pes_fixed_header_size || pes[0] != 0 || pes[1] != 0 || pes[2] != 1 || pes[3] != private_stream_1 ||
        (pes[6] & marker_mask) != marker_bits) {
        ++stats_.rejected_pes_packets;
        return;
    }
    const std::size_t stated = (std::size_t{pes[4]} << 8) | pes[5];
    if (stated != 0 && pes.size() < pes_prefix_size + stated) { ++stats_.truncated_pes_packets; }
    const std::size_t data_at = pes_fixed_header_size + pes[8];
    if (data_at > pes.size()) {
        ++stats_.rejected_pes_packets;
        return;
    }
    std::optional<std::uint64_t> pts;
    if ((pes[7] & pts_flag) != 0 && pes[8] >= pts_size) { pts = read_pts(pes.subspan(pes_fixed_header_size)); }
    ++stats_.pes_packets;
    units_.read(pes.subspan(data_at), pts);
}

} // namespace qvn::application::teletext
