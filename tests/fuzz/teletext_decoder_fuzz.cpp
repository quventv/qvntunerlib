/// @file Fuzzes the cutting of a byte stream into transport packets and the decoder behind it.
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <span>

#include "application/silent_diagnostics.hpp"
#include "application/teletext/teletext_decoder.hpp"
#include "application/transport_aligner.hpp"

/// @brief Runs one input of the fuzzer.
/// @param data The bytes of the input.
/// @param size The number of bytes.
/// @return Always 0.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size)
{
    using namespace qvn::application::teletext;
    using qvn::application::TransportAligner;
    if (size < 2) { return 0; }
    const std::size_t chunk = 1 + data[0];
    const std::span<const std::uint8_t> input(data + 1, size - 1);

    TransportAligner aligner;
    std::size_t emitted = 0;
    const auto check = [&emitted](std::span<const std::uint8_t> packet) {
        if (packet.size() != TransportAligner::packet_size || packet[0] != 0x47) { std::abort(); }
        ++emitted;
    };
    for (std::size_t at = 0; at < input.size(); at += chunk) { aligner.feed(input.subspan(at, std::min(chunk, input.size() - at)), check); }
    aligner.finish(check);
    if (emitted * TransportAligner::packet_size + aligner.skipped_bytes() > input.size()) { std::abort(); }

    qvn::application::SilentDiagnostics diagnostics;
    TeletextDecoder decoder(0x123, diagnostics);
    for (std::size_t at = 0; at < input.size(); at += chunk) { decoder.feed(input.subspan(at, std::min(chunk, input.size() - at))); }
    decoder.flush();
    static_cast<void>(decoder.stats());
    return 0;
}