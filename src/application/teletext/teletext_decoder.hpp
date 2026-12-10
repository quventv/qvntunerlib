#pragma once

#include <cstdint>
#include <mutex>
#include <span>

#include "application/teletext/page_assembler.hpp"
#include "application/teletext/page_cache.hpp"
#include "application/teletext/pes_reader.hpp"
#include "application/teletext/transport_aligner.hpp"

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
    /// @exception std::invalid_argument The PID does not fit 13 bits.
    explicit TeletextDecoder(std::uint16_t pid);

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
    mutable std::mutex mutex_;
    TeletextReadStats read_;
    TeletextAssemblyStats assembly_;
    TeletextRenderStats rendering_;
    TeletextPageCache cache_;
    TeletextPageAssembler assembler_{cache_, assembly_, rendering_};
    TeletextPesReader reader_;
    TransportAligner aligner_;
};

} // namespace qvn::application::teletext