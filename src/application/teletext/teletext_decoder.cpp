#include "application/teletext/teletext_decoder.hpp"

namespace qvn::application::teletext {

namespace {

/// @brief The site of the lines of the decoder.
constexpr std::string_view site = "teletext.decoder";

/// @brief How many rejected PES packets pass between two warnings.
constexpr std::uint64_t rejections_per_warning = 100;

} // namespace

TeletextDecoder::TeletextDecoder(std::uint16_t pid, Diagnostics& diagnostics)
    : diagnostics_(diagnostics), cache_(diagnostics), assembler_(cache_, assembly_, rendering_, diagnostics), reader_(pid, assembler_, read_)
{
}

void TeletextDecoder::feed(std::span<const std::uint8_t> bytes)
{
    const std::scoped_lock lock(mutex_);
    auto take = [this](std::span<const std::uint8_t> packet) { reader_.feed(packet); };
    aligner_.feed(bytes, take);
    watch_counters();
}

void TeletextDecoder::flush()
{
    const std::scoped_lock lock(mutex_);
    auto take = [this](std::span<const std::uint8_t> packet) { reader_.feed(packet); };
    aligner_.finish(take);
    reader_.flush();
    assembler_.flush();
    watch_counters();
}

TeletextDecoderStats TeletextDecoder::stats() const
{
    const std::scoped_lock lock(mutex_);
    return {read_, assembly_, rendering_, aligner_.skipped_bytes()};
}

void TeletextDecoder::watch_counters()
{
    const std::uint64_t rejection_steps = read_.rejected_pes_packets / rejections_per_warning;
    if (rejection_steps > rejections_warned_) {
        rejections_warned_ = rejection_steps;
        diagnostics_.warning(site, "{} PES packets of the teletext PID have been rejected.", read_.rejected_pes_packets);
    }
    if (read_.scrambled_transport_packets != 0 && !scrambling_warned_) {
        scrambling_warned_ = true;
        diagnostics_.warning(site, "The teletext PID carries scrambled packets, which are not read.");
    }
}

} // namespace qvn::application::teletext