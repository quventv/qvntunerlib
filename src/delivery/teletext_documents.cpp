#include "delivery/teletext_documents.hpp"

#include <algorithm>
#include <format>

#include <nlohmann/json.hpp>

#include "application/teletext/utf8_writer.hpp"

namespace qvn::delivery {

namespace {

/// @brief The JSON type of the documents, which keeps the order of its members.
using Json = nlohmann::ordered_json;
using application::teletext::CellSize;
using application::teletext::TeletextCell;

/// @brief The bit that tells a cell flashes.
constexpr unsigned flash_bit = 1;
/// @brief The bit that tells a cell is boxed.
constexpr unsigned boxed_bit = 2;
/// @brief The bit that tells a cell is concealed.
constexpr unsigned concealed_bit = 4;
/// @brief The bit that tells a cell is a mosaic.
constexpr unsigned mosaic_bit = 8;
/// @brief The bit that tells a mosaic is separated.
constexpr unsigned separated_bit = 16;
/// @brief The bit that tells a cell is the upper half of a double height character.
constexpr unsigned upper_bit = 32;
/// @brief The bit that tells a cell is the lower half of a double height character.
constexpr unsigned lower_bit = 64;

/// @brief Writes a document as compact text, replacing invalid UTF-8.
/// @param document The document.
/// @return The text.
std::string dump(const Json& document)
{
    return document.dump(-1, ' ', false, Json::error_handler_t::replace);
}

/// @brief Writes a cell as `[text, foreground, background, flags]`.
/// @param cell The cell.
/// @return The array.
Json cell_of(const TeletextCell& cell)
{
    const application::teletext::Utf8Writer utf8;
    std::string text;
    utf8.append(text, cell.character);
    if (cell.combining != 0) { utf8.append(text, cell.combining); }
    const unsigned flags = (cell.flash ? flash_bit : 0U) | (cell.boxed ? boxed_bit : 0U) | (cell.concealed ? concealed_bit : 0U) |
                           (cell.mosaic ? mosaic_bit : 0U) | (cell.separated ? separated_bit : 0U) |
                           (cell.size == CellSize::double_height ? upper_bit : 0U) | (cell.size == CellSize::double_height_lower ? lower_bit : 0U);
    return Json::array({text, static_cast<unsigned>(cell.foreground), static_cast<unsigned>(cell.background), flags});
}

} // namespace

std::string TeletextDocuments::label(std::uint8_t magazine, std::uint8_t page) const
{
    return std::format("{:x}{:02x}", static_cast<unsigned>(magazine), static_cast<unsigned>(page));
}

std::string TeletextDocuments::list(const std::vector<application::teletext::TeletextPageKey>& keys, std::uint64_t sequence) const
{
    Json pages = Json::array();
    for (const auto& key : keys) {
        const std::string name = label(key.magazine, key.page);
        if (pages.empty() || pages.back()["page"] != name) { pages.push_back(Json{{"page", name}, {"subcodes", Json::array()}}); }
        pages.back()["subcodes"].push_back(std::format("{:04x}", key.subcode));
    }
    return dump(Json{{"sequence", sequence}, {"pages", pages}});
}

std::string TeletextDocuments::page(const application::teletext::TeletextPage& shown) const
{
    const auto& header = shown.header();
    Json rows = Json::array();
    for (std::size_t row = 0; row < application::teletext::TeletextPage::rows; ++row) {
        Json cells = Json::array();
        for (const TeletextCell& cell : shown.row(row)) { cells.push_back(cell_of(cell)); }
        rows.push_back(std::move(cells));
    }
    const auto pts = shown.pts();
    return dump(Json{{"page", label(header.magazine, header.page)}, {"subcode", std::format("{:04x}", header.subcode)},
        {"pts", pts.has_value() ? Json(*pts) : Json(nullptr)},
        {"flags", {{"erase", header.erase}, {"newsflash", header.newsflash}, {"subtitle", header.subtitle}, {"suppressHeader", header.suppress_header},
                      {"update", header.update}, {"interrupted", header.interrupted}, {"inhibitDisplay", header.inhibit_display}, {"serial", header.serial}}},
        {"nationalOption", header.national_option}, {"rows", rows}});
}

std::string TeletextDocuments::change(const application::teletext::TeletextPageKey& key, std::uint64_t sequence) const
{
    return dump(Json{{"page", label(key.magazine, key.page)}, {"subcode", std::format("{:04x}", key.subcode)}, {"sequence", sequence}});
}

std::string TeletextDocuments::cue(const application::teletext::TeletextCue& shown) const
{
    Json lines = Json::array();
    for (const auto& line : shown.lines) { lines.push_back(line); }
    return dump(Json{{"start", shown.start_pts}, {"duration", shown.duration_ticks}, {"lines", lines}});
}

std::shared_ptr<const std::string> TeletextRenderedPages::page(const application::teletext::TeletextPage& shown) const
{
    std::vector<std::shared_ptr<const Entry>> candidates;
    {
        const std::scoped_lock lock(mutex_);
        candidates.assign(kept_.begin(), kept_.end());
    }
    const auto found = std::ranges::find_if(candidates, [&shown](const auto& each) { return each->page == shown; });
    if (found != candidates.end()) {
        keep(*found);
        return (*found)->document;
    }
    auto document = std::make_shared<const std::string>(TeletextDocuments().page(shown));
    keep(std::make_shared<const Entry>(Entry{shown, document}));
    return document;
}

void TeletextRenderedPages::keep(const std::shared_ptr<const Entry>& entry) const
{
    const std::scoped_lock lock(mutex_);
    kept_.remove(entry);
    kept_.push_front(entry);
    if (kept_.size() > capacity) { kept_.pop_back(); }
}

} // namespace qvn::delivery