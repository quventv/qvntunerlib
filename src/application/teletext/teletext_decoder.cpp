#include "application/teletext/teletext_decoder.hpp"

namespace qvn::application::teletext {

TeletextDecoder::TeletextDecoder(std::uint16_t pid) : reader_(pid, assembler_, read_) {}

void TeletextDecoder::feed(std::span<const std::uint8_t> bytes)
{
    const std::scoped_lock lock(mutex_);
    aligner_.feed(bytes, [this](std::span<const std::uint8_t> packet) { reader_.feed(packet); });
}

void TeletextDecoder::flush()
{
    const std::scoped_lock lock(mutex_);
    aligner_.finish([this](std::span<const std::uint8_t> packet) { reader_.feed(packet); });
    reader_.flush();
    assembler_.flush();
}

TeletextDecoderStats TeletextDecoder::stats() const
{
    const std::scoped_lock lock(mutex_);
    return {read_, assembly_, rendering_, aligner_.skipped_bytes()};
}

} // namespace qvn::application::teletext