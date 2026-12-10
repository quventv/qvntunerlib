#include "application/teletext/pes_reader.hpp"

#include <algorithm>
#include <stdexcept>

namespace qvn::application::teletext {

namespace {

constexpr std::uint8_t sync_byte = 0x47;
constexpr std::uint16_t pid_mask = 0x1FFF;
constexpr std::uint8_t private_stream_1 = 0xBD;
constexpr std::size_t pes_prefix_size = 6;
constexpr std::size_t pes_fixed_header_size = 9;

} // namespace

TeletextPesReader::TeletextPesReader(std::uint16_t pid, TeletextPacketSink& sink, TeletextReadStats& stats)
    : pid_(pid), stats_(stats), units_(sink, stats)
{
    if (pid > pid_mask) { throw std::invalid_argument("teletext PID"); }
}

void TeletextPesReader::feed(std::span<const std::uint8_t> packet)
{
    ++stats_.transport_packets;
    if (packet.size() != transport_size || packet[0] != sync_byte) {
        ++stats_.malformed_transport_packets;
        return;
    }
    if (((static_cast<std::uint16_t>(packet[1] & 0x1FU) << 8) | packet[2]) != pid_) {
        ++stats_.foreign_transport_packets;
        return;
    }
    if ((packet[1] & 0x80U) != 0) {
        ++stats_.errored_transport_packets;
        drop();
        last_counter_.reset();
        return;
    }
    const bool starts = (packet[1] & 0x40U) != 0;
    const unsigned control = (packet[3] >> 4) & 3U;
    const std::uint8_t counter = packet[3] & 0x0FU;
    if (control == 0) {
        ++stats_.malformed_transport_packets;
        return;
    }
    std::size_t payload_at = 4;
    if ((control & 2U) != 0) { payload_at = 5 + std::size_t{packet[4]}; }
    if (payload_at > transport_size) {
        ++stats_.malformed_transport_packets;
        drop();
        return;
    }
    if ((control & 1U) == 0) { return; }
    if (last_counter_.has_value()) {
        if (counter == *last_counter_) { return; }
        if (counter != ((*last_counter_ + 1U) & 0x0FU)) {
            ++stats_.continuity_gaps;
            drop();
        }
    }
    last_counter_ = counter;
    const auto payload = packet.subspan(payload_at);
    if (starts) {
        finish();
        collecting_ = true;
    }
    if (collecting_) { append(payload); }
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

void TeletextPesReader::process(std::span<const std::uint8_t> pes) const
{
    if (pes.size() < pes_fixed_header_size || pes[0] != 0 || pes[1] != 0 || pes[2] != 1 || pes[3] != private_stream_1 ||
        (pes[6] & 0xC0U) != 0x80) {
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
    ++stats_.pes_packets;
    units_.read(pes.subspan(data_at));
}

} // namespace qvn::application::teletext
