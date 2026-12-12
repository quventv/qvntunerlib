#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "application/diagnostics.hpp"
#include "application/teletext/hamming.hpp"
#include "application/teletext/page_renderer.hpp"
#include "application/teletext/teletext_packet.hpp"
#include "application/teletext/teletext_page.hpp"

namespace qvn::application::teletext {

/// @brief The packet number of a page header, X/0.
inline constexpr std::size_t magazine_count = 8;

/// @brief The packet row of a page header.
inline constexpr std::size_t packet_header = 0;
/// @brief The first and last packet numbers of the rows of text, X/1 to X/24.
inline constexpr std::size_t packet_first_text = 1;
inline constexpr std::size_t packet_last_text = 24;
/// @brief The packet number of local enhancement data, X/26.
inline constexpr std::size_t packet_enhancement = 26;
/// @brief The packet number of the page designation, X/28.
inline constexpr std::size_t packet_page_designation = 28;
/// @brief The packet number of the magazine designation, M/29.
inline constexpr std::size_t packet_magazine_designation = 29;

/// @brief Receives the pages an assembler completes, in the order they end.
class TeletextPageSink {
public:
    virtual ~TeletextPageSink() = default;

    /// @brief Takes one page.
    /// @param page The page, valid during the call.
    virtual void page(const TeletextPage& page) = 0;

protected:
    TeletextPageSink() = default;
    TeletextPageSink(const TeletextPageSink&) = default;
    TeletextPageSink& operator=(const TeletextPageSink&) = default;
};

/// @brief Counts what the assembly of pages did, for the caller to report.
struct TeletextAssemblyStats {
    /// @brief The page headers read.
    std::uint64_t headers = 0;
    /// @brief The pages handed to the sink.
    std::uint64_t pages = 0;
    /// @brief The headers whose page address or control bits could not be read; they are left out.
    std::uint64_t unreadable_headers = 0;
    /// @brief The headers of page 0xFF, which only end the page before them.
    std::uint64_t filler_headers = 0;
    /// @brief The rows of text, enhancement or links that came with no page in progress in their magazine.
    std::uint64_t orphan_packets = 0;
    /// @brief The packets of rows or designations this decoder does not use: row 25, 27, 30 and 31, and designation codes other than 0 and 4.
    std::uint64_t ignored_packets = 0;
    /// @brief The enhancement or designation packets whose designation code or triplets could not be read.
    std::uint64_t unreadable_enhancements = 0;
    /// @brief The pages that state a page function other than a basic page of text and are not handed on.
    std::uint64_t non_text_pages = 0;
};

/// @brief Puts the packets of a teletext service back into pages (ETSI EN 300 706, clauses 7.2 and 9).
/// @details A page starts at a header (row 0) and ends at the next header: in serial mode (control bit C11) the next
/// header of any magazine, in parallel mode the next header of the same magazine. Rows 1 to 24 fill the page, the
/// packets X/26 enhance it, and the designation of its default character sets comes, in order of precedence, from its
/// own packet X/28/0, its X/28/4, the M/29/0 or M/29/4 of its magazine, or the national option bits of its header. A
/// header of page 0xFF is a filler and ends a page without starting one. A page that states a function other than a
/// basic page of text is not handed on.
class TeletextPageAssembler final : public TeletextPacketSink {
public:
    /// @brief Makes an assembler.
    /// @param sink Takes the pages; it must outlive the assembler.
    /// @param assembly Counts what the assembly did; it must outlive the assembler.
    /// @param rendering Counts what the rendering of pages could not use; it must outlive the assembler.
    /// @param diagnostics Takes the lines the assembler writes: pages closed or dropped at Debug, packets left out at Trace.
    TeletextPageAssembler(TeletextPageSink& sink, TeletextAssemblyStats& assembly, TeletextRenderStats& rendering, Diagnostics& diagnostics) noexcept
        : sink_(sink), assembly_(assembly), rendering_(rendering), diagnostics_(diagnostics)
    {
    }

    /// @brief Takes one packet.
    /// @param packet The packet.
    void packet(const TeletextPacket& packet) override;

    /// @brief Ends the pages in progress, as when the stream ends.
    void flush();

private:
    /// @brief Holds a page while its packets arrive.
    struct Building {
        TeletextPageContent content;
        std::optional<std::uint8_t> page_designation;
        std::optional<std::uint8_t> page_designation_fallback;
        bool text = true;
    };

    /// @brief Holds what a magazine states for all its pages.
    struct Magazine {
        std::optional<Building> building;
        std::optional<std::uint8_t> designation;
        std::optional<std::uint8_t> designation_fallback;
    };

    /// @brief What a designation packet says: the designation code, 0 or 4, and the first triplet.
    struct Designation {
        std::uint8_t code;
        std::uint32_t triplet;
    };

    using Handler = void (TeletextPageAssembler::*)(const TeletextPacket&, Magazine&);

    /// @brief Says which handler takes the packets of a range of packet numbers.
    struct PacketKind {
        std::size_t first_row;
        std::size_t last_row;
        Handler handler;
    };

    void header(const TeletextPacket& packet, Magazine& magazine);
    [[nodiscard]] std::optional<TeletextPageHeader> read_header(const TeletextPacket& packet) const;
    void text_row(const TeletextPacket& packet, Magazine& magazine);
    void enhancement(const TeletextPacket& packet, Magazine& magazine);
    void page_designation(const TeletextPacket& packet, Magazine& magazine);
    void magazine_designation(const TeletextPacket& packet, Magazine& magazine);
    void finish(Magazine& magazine);
    void note_orphan(const TeletextPacket& packet);
    [[nodiscard]] std::optional<Designation> read_designation(const TeletextPacket& packet);
    [[nodiscard]] std::optional<std::uint32_t> first_triplet(const TeletextPacket& packet) const;

    /// @brief The packets this assembler understands, by packet number (EN 300 706 clause 9); any other number is ignored.
    static constexpr std::array<PacketKind, 5> kinds{{
        {packet_header, packet_header, &TeletextPageAssembler::header},
        {packet_first_text, packet_last_text, &TeletextPageAssembler::text_row},
        {packet_enhancement, packet_enhancement, &TeletextPageAssembler::enhancement},
        {packet_page_designation, packet_page_designation, &TeletextPageAssembler::page_designation},
        {packet_magazine_designation, packet_magazine_designation, &TeletextPageAssembler::magazine_designation},
    }};

    TeletextPageSink& sink_;
    TeletextAssemblyStats& assembly_;
    TeletextRenderStats& rendering_;
    Diagnostics& diagnostics_;
    Hamming84 nibbles_;
    Hamming2418 triplets_;
    TeletextPageRenderer renderer_;
    std::array<Magazine, magazine_count> magazines_{};
};

} // namespace qvn::application::teletext
