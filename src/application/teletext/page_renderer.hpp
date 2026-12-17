#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "application/teletext/character_sets.hpp"
#include "application/teletext/hamming.hpp"
#include "application/teletext/teletext_packet.hpp"
#include "application/teletext/teletext_page.hpp"

namespace qvn::application::teletext {

/// @brief Holds the 40 coded bytes of one row of a page.
using TeletextRow = std::array<std::uint8_t, TeletextPacket::data_size>;

/// @brief Holds what was received of a page, before it is decoded.
struct TeletextPageContent {
    /// @brief The number of packets X/26 a page may carry, one for each designation code.
    static constexpr std::size_t enhancement_count = 16;

    /// @brief The header.
    TeletextPageHeader header;
    /// @brief The coded bytes of rows 0 to 24; row 0 holds the data of the header packet, from the page number on.
    std::array<std::optional<TeletextRow>, TeletextPage::rows> rows;
    /// @brief The packets X/26, by designation code; each holds that code and 13 triplets.
    std::array<std::optional<TeletextRow>, enhancement_count> enhancements;
    /// @brief The seven bits of the designation of default sets of the page or the magazine (table 32), when one was received.
    std::optional<std::uint8_t> designation;
    /// @brief The presentation time stamp of the header packet, in 90 kHz ticks of 33 bits, when it had one.
    std::optional<std::uint64_t> pts;
};

/// @brief Counts what the rendering of pages could not use, for the caller to report.
struct TeletextRenderStats {
    /// @brief The characters whose parity was even and that were shown as spaces.
    std::uint64_t parity_errors = 0;
    /// @brief The triplets of enhancement packets that could not be read.
    std::uint64_t triplet_errors = 0;
    /// @brief The triplets of enhancement packets whose function this decoder does not carry out.
    std::uint64_t ignored_triplets = 0;
    /// @brief The pages whose default character set has no table here and were shown with the English one.
    std::uint64_t unsupported_character_sets = 0;
    /// @brief The control characters that switch to a second character set, which this decoder does not carry out.
    std::uint64_t ignored_escapes = 0;
    /// @brief The rows of text dropped because the row above holds double height characters.
    std::uint64_t rows_under_double_height = 0;
};

/// @brief Turns what was received of a page into its grid of cells (ETSI EN 300 706, presentation levels 1 and 1.5).
/// @details Level 1 follows clause 12.2: the 32 spacing attributes with their set-at and set-after timing, hold mosaics,
/// double height, the national option sub-sets of the Latin G0 set and the block mosaics. Level 1.5 follows clause 12.3
/// for packets X/26: the active position, G0 characters with or without a diacritical mark, and G2 characters. A
/// triplet of any other function is counted and left. A row that was not received is spaces. The black colour codes,
/// which the standard gives to level 2.5, are honoured at every level because broadcast pages rely on them.
class TeletextPageRenderer final {
public:
    /// @brief Renders a page.
    /// @param content What was received.
    /// @param stats Counts what could not be used.
    /// @return The page.
    [[nodiscard]] TeletextPage render(const TeletextPageContent& content, TeletextRenderStats& stats) const;

private:
    /// @brief Names where a row of text is drawn: the page, the row and the first column to write.
    struct RowTarget {
        /// @brief The page.
        TeletextPage& page;
        /// @brief The row.
        std::size_t row;
        /// @brief The first column to write.
        std::size_t first_column;
    };

    /// @brief Draws the rows of text of a page.
    /// @param content What was received.
    /// @param option The national option sub-set.
    /// @param page Receives the cells.
    /// @param stats Counts what could not be used.
    void render_text(const TeletextPageContent& content, NationalOption option, TeletextPage& page, TeletextRenderStats& stats) const;

    /// @brief Draws one row.
    /// @param row The coded bytes of the row.
    /// @param target Where the row is drawn.
    /// @param option The national option sub-set.
    /// @param stats Counts what could not be used.
    void render_row(const TeletextRow& row, const RowTarget& target, NationalOption option, TeletextRenderStats& stats) const;

    /// @brief Fills a row that lies under a row of double height characters.
    /// @param row_index The row.
    /// @param page The page.
    void render_below_double_height(std::size_t row_index, TeletextPage& page) const;

    /// @brief Applies the packets X/26 of a page.
    /// @param content What was received.
    /// @param page The page, which receives the characters.
    /// @param stats Counts what could not be used.
    /// @param designation The sets the page designates.
    void enhance(const TeletextPageContent& content, TeletextPage& page, TeletextRenderStats& stats, const SetDesignation& designation) const;

    /// @brief The code tables.
    CharacterSets sets_;
    /// @brief Decodes the triplets of the enhancement packets.
    Hamming2418 triplets_;
};

} // namespace qvn::application::teletext
