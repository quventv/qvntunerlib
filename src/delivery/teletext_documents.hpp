#pragma once

#include <cstddef>
#include <cstdint>
#include <list>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "application/teletext/page_cache.hpp"
#include "application/teletext/subtitle_extractor.hpp"
#include "application/teletext/teletext_page.hpp"

namespace qvn::delivery {

/// @brief Writes the JSON documents of the teletext routes.
class TeletextDocuments final {
public:
    /// @brief Writes the number of a page as it is shown: the magazine digit and two hexadecimal digits.
    /// @param magazine The magazine, 1 to 8.
    /// @param page The page number, 0x00 to 0xFE.
    /// @return The three characters, such as `100` or `1a5`.
    [[nodiscard]] std::string label(std::uint8_t magazine, std::uint8_t page) const;

    /// @brief Writes the list of the pages held.
    /// @param keys The keys, in order.
    /// @param sequence The number of the latest change of the cache.
    /// @return `{"sequence":n,"pages":[{"page":"100","subcodes":["0000"]}]}`, the pages in order with the sub-codes as four hexadecimal digits.
    [[nodiscard]] std::string list(const std::vector<application::teletext::TeletextPageKey>& keys, std::uint64_t sequence) const;

    /// @brief Writes a page.
    /// @param shown The page.
    /// @return The document: `page`, `subcode`, `pts` (90 kHz ticks or null), the control bits of the header as `flags`,
    /// `nationalOption` and `rows`, 25 rows of 40 cells; a cell is `[text, foreground, background, flags]` with the colours
    /// 0 to 7 (black, red, green, yellow, blue, magenta, cyan, white) and the flags as bits: 1 flash, 2 boxed, 4 concealed,
    /// 8 mosaic, 16 separated, 32 upper half of a double height character, 64 lower half.
    [[nodiscard]] std::string page(const application::teletext::TeletextPage& shown) const;

    /// @brief Writes the notice of a change.
    /// @param key The page stored.
    /// @param sequence The number of the change.
    /// @return `{"page":"100","subcode":"0000","sequence":n}`.
    [[nodiscard]] std::string change(const application::teletext::TeletextPageKey& key, std::uint64_t sequence) const;

    /// @brief Writes a subtitle.
    /// @param shown The cue.
    /// @return `{"start":ticks,"duration":ticks,"lines":["..."]}`.
    [[nodiscard]] std::string cue(const application::teletext::TeletextCue& shown) const;
};

/// @brief Keeps the documents of the pages written last, so that a page nobody changed is not written again.
/// @details A page is found by comparing it with the pages kept, which costs far less than writing its thousand cells.
/// The `capacity` pages used last are kept, a megabyte or so. It may be used from any thread; two requests for one new
/// page may both write it.
class TeletextRenderedPages final {
public:
    /// @brief The most pages kept.
    static constexpr std::size_t capacity = 16;

    /// @brief Gets the document of a page, kept or written now.
    /// @param shown The page.
    /// @return The document `TeletextDocuments::page` writes for it.
    [[nodiscard]] std::shared_ptr<const std::string> page(const application::teletext::TeletextPage& shown) const;

private:
    struct Entry {
        application::teletext::TeletextPage page;
        std::shared_ptr<const std::string> document;
    };

    mutable std::mutex mutex_;
    mutable std::list<Entry> kept_;
};

} // namespace qvn::delivery