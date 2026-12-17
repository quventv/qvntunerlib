#pragma once

#include <cstdint>
#include <mutex>
#include <span>

#include "application/diagnostics.hpp"
#include "application/teletext/page_assembler.hpp"
#include "application/teletext/page_cache.hpp"
#include "application/teletext/pes_reader.hpp"
#include "application/transport_aligner.hpp"

namespace qvn::application::teletext {

/// @brief Gathers every count a decoder keeps.
struct TeletextDecoderStats {
    /// @brief What the reading of transport and PES packets counted.
    TeletextReadStats read;
    /// @brief What the assembly of pages counted.
    TeletextAssemblyStats assembly;
    /// @brief What the rendering of pages counted.
    TeletextRenderStats rendering;
    /// @brief The bytes of the stream that started no transport packet.
    std::uint64_t skipped_bytes = 0;
};

/// @brief Decodes the teletext of a service: stream bytes in, a cache of pages out.
/// @details The decoder cuts the stream into transport packets, reads those of one PID as PES packets of teletext,
/// assembles pages from them and keeps the latest of each in a cache that other threads may read. One thread feeds a
/// decoder; its counts may be read from any thread.
class TeletextDecoder final {
public:
    /// @brief Makes a decoder.
    /// @param pid The PID of the teletext of the service, 13 bits.
    /// @param diagnostics Takes the lines the decoder and its parts write; it must outlive the decoder.
    /// @details Precondition: the PID fits 13 bits.
    TeletextDecoder(std::uint16_t pid, Diagnostics& diagnostics);

    TeletextDecoder(const TeletextDecoder&) = delete;
    TeletextDecoder& operator=(const TeletextDecoder&) = delete;

    /// @brief Takes in bytes of the stream.
    /// @param bytes The bytes, of any size and alignment.
    void feed(std::span<const std::uint8_t> bytes);

    /// @brief Ends the packet and the pages in progress, as when the stream ends.
    void flush();

    /// @brief Gets the cache of pages.
    /// @return The cache.
    [[nodiscard]] TeletextPageCache& cache() noexcept { return cache_; }

    /// @brief Gets the cache of pages.
    /// @return The cache.
    [[nodiscard]] const TeletextPageCache& cache() const noexcept { return cache_; }

    /// @brief Gets the counts.
    /// @return A copy of the counts as they stand.
    [[nodiscard]] TeletextDecoderStats stats() const;

private:
    /// @brief Writes a warning when the rejections pass a step, and one when the PID carries scrambled packets; the lock is held.
    void watch_counters();

    /// @brief Guards the whole decoder, so that one thread feeds while others read the counts.
    mutable std::mutex mutex_;
    /// @brief What the reading counted.
    TeletextReadStats read_;
    /// @brief What the assembly counted.
    TeletextAssemblyStats assembly_;
    /// @brief What the rendering counted.
    TeletextRenderStats rendering_;
    /// @brief Takes the lines.
    Diagnostics& diagnostics_;
    /// @brief The pages.
    TeletextPageCache cache_;
    /// @brief Puts the packets back into pages.
    TeletextPageAssembler assembler_;
    /// @brief Reads the packets out of the PES packets.
    TeletextPesReader reader_;
    /// @brief Cuts the stream into transport packets.
    TransportAligner aligner_;
    /// @brief The steps of rejections already warned about.
    std::uint64_t rejections_warned_ = 0;
    /// @brief Whether the scrambling was already warned about.
    bool scrambling_warned_ = false;
};

} // namespace qvn::application::teletext