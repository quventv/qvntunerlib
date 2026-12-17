#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <optional>
#include <utility>

#include "cabi/arguments.hpp"
#include "cabi/boundary.hpp"
#include "cabi/first_version.hpp"
#include "cabi/hand_over.hpp"
#include "cabi/handles.hpp"
#include "cabi/publication.hpp"
#include "cabi/statuses.hpp"
#include "cabi/teletext_records.hpp"
#include "cabi/teletext_sink.hpp"
#include "qvntuner/qvntuner.h"

using qvn::cabi::Arguments;
using qvn::cabi::Boundary;
using qvn::cabi::HandOver;
using qvn::cabi::Publication;
using qvn::cabi::Statuses;
using qvn::cabi::TeletextCallbackSink;
using qvn::cabi::TeletextRecords;

namespace {

/// @brief The most a caller may ask a call to wait, as the header states it.
constexpr std::chrono::milliseconds longest_wait{QVN_TELETEXT_LONGEST_WAIT_MS};

/// @brief Makes the wait of a call from the milliseconds the caller gave.
/// @param milliseconds What the caller asked.
/// @return The wait, at most `longest_wait`.
std::chrono::milliseconds wait_of(uint32_t milliseconds) noexcept
{
    return (std::min)(std::chrono::milliseconds{milliseconds}, longest_wait);
}

/// @brief Reads an address from its number.
/// @param number The magazine times 256 plus the page number.
/// @return The address, or nothing for a number outside 0x100 to 0x8FF.
std::optional<qvntuner::TeletextAddress> address_of(uint32_t number) noexcept
{
    if (number < 0x100 || number > 0x8FF) { return std::nullopt; }
    return qvntuner::TeletextAddress::from_parts(static_cast<std::uint8_t>(number >> 8), static_cast<std::uint8_t>(number & 0xFF));
}

// The grid of the header is the page grid.
static_assert(QVN_TELETEXT_ROWS == qvntuner::TeletextPage::rows);
static_assert(QVN_TELETEXT_COLUMNS == qvntuner::TeletextPage::columns);
static_assert(QVN_TELETEXT_CELLS == qvntuner::TeletextPage::rows * qvntuner::TeletextPage::columns);

} // namespace

qvn_status qvn_session_teletext_index(qvn_session* session, uint32_t channel, uint32_t wait_ms, qvn_teletext_index** out)
{
    if (!Arguments().all(session, out)) { return QVN_STATUS_INVALID_ARGUMENT; }
    *out = nullptr;
    return Boundary(session->log.get()).run("teletext index", [&]() -> qvn_status {
        auto pages = session->session.teletext_pages(channel, wait_of(wait_ms));
        if (!pages) { return Statuses().of(pages.error()); }
        HandOver().give(out, std::make_unique<qvn_teletext_index>(qvn_teletext_index{std::move(*pages)}));
        return QVN_STATUS_OK;
    });
}

uint64_t qvn_teletext_index_sequence(const qvn_teletext_index* index)
{
    return index == nullptr ? 0 : index->index.sequence;
}

uint64_t qvn_teletext_index_count(const qvn_teletext_index* index)
{
    return index == nullptr ? 0 : index->index.pages.size();
}

qvn_status qvn_teletext_index_get(const qvn_teletext_index* index, uint64_t page, qvn_teletext_entry* out)
{
    if (!Arguments().all(index, out) || page >= index->index.pages.size()) { return QVN_STATUS_INVALID_ARGUMENT; }
    return Boundary().run("teletext entry", [&]() -> qvn_status {
        return Publication().into(out, TeletextRecords().of(index->index.pages[static_cast<std::size_t>(page)]));
    });
}

qvn_status qvn_teletext_index_subcode(const qvn_teletext_index* index, uint64_t page, uint64_t position, uint32_t* subcode)
{
    if (!Arguments().all(index, subcode)) { return QVN_STATUS_INVALID_ARGUMENT; }
    *subcode = 0;
    if (page >= index->index.pages.size()) { return QVN_STATUS_INVALID_ARGUMENT; }
    const auto& subcodes = index->index.pages[static_cast<std::size_t>(page)].subcodes;
    if (position >= subcodes.size()) { return QVN_STATUS_INVALID_ARGUMENT; }
    *subcode = subcodes[static_cast<std::size_t>(position)];
    return QVN_STATUS_OK;
}

void qvn_teletext_index_destroy(qvn_teletext_index* index)
{
    delete index;
}

qvn_status qvn_session_teletext_page(qvn_session* session, uint32_t channel, uint32_t address, uint32_t has_subcode, uint32_t subcode,
    uint32_t wait_ms, qvn_teletext_page** out)
{
    if (!Arguments().all(session, out)) { return QVN_STATUS_INVALID_ARGUMENT; }
    *out = nullptr;
    const auto page = address_of(address);
    if (!page) { return QVN_STATUS_INVALID_ARGUMENT; }
    return Boundary(session->log.get()).run("teletext page", [&]() -> qvn_status {
        // Too wide for 16 bits is past the last anyway.
        const std::optional<std::uint16_t> chosen = has_subcode != 0 ? std::optional<std::uint16_t>(static_cast<std::uint16_t>((std::min)(subcode, uint32_t{(std::numeric_limits<std::uint16_t>::max)()}))) : std::nullopt;
        auto found = session->session.teletext_page(channel, *page, chosen, wait_of(wait_ms));
        if (!found) { return Statuses().of(found.error()); }
        HandOver().give(out, std::make_unique<qvn_teletext_page>(qvn_teletext_page{std::move(*found)}));
        return QVN_STATUS_OK;
    });
}

qvn_status qvn_teletext_page_info(const qvn_teletext_page* page, qvn_teletext_info* out)
{
    if (!Arguments().all(page, out)) { return QVN_STATUS_INVALID_ARGUMENT; }
    return Boundary().run("teletext header", [&]() -> qvn_status { return Publication().into(out, TeletextRecords().info_of(page->page)); });
}

qvn_status qvn_teletext_page_cell(const qvn_teletext_page* page, uint32_t row, uint32_t column, qvn_teletext_cell* out)
{
    if (!Arguments().all(page, out) || row >= qvntuner::TeletextPage::rows || column >= qvntuner::TeletextPage::columns) { return QVN_STATUS_INVALID_ARGUMENT; }
    return Boundary().run("teletext cell", [&]() -> qvn_status { return Publication().into(out, TeletextRecords().of(page->page.cells[row][column])); });
}

qvn_status qvn_teletext_page_cells(const qvn_teletext_page* page, qvn_teletext_cell* out, uint64_t capacity)
{
    if (!Arguments().all(page, out) || capacity < QVN_TELETEXT_CELLS || out->struct_size < qvn::cabi::FirstVersion<qvn_teletext_cell>::size) {
        return QVN_STATUS_INVALID_ARGUMENT;
    }
    // A spacing that overflows a narrow size is refused.
    constexpr std::size_t widest_spacing = (std::numeric_limits<std::size_t>::max)() / QVN_TELETEXT_CELLS;
    if constexpr (widest_spacing < (std::numeric_limits<uint32_t>::max)()) {
        if (out->struct_size > widest_spacing) { return QVN_STATUS_INVALID_ARGUMENT; }
    }
    return Boundary().run("teletext cells", [&]() -> qvn_status {
        // Elements are spaced as the first one's size says.
        const std::size_t stride = out->struct_size;
        auto* const first = reinterpret_cast<unsigned char*>(out);
        std::size_t at = 0;
        for (const auto& row : page->page.cells) {
            for (const qvntuner::TeletextCell& cell : row) {
                // Built aside: an oddly sized element may be misaligned.
                qvn_teletext_cell written{};
                written.struct_size = static_cast<uint32_t>(stride);
                if (const auto done = Publication().into(&written, TeletextRecords().of(cell)); done != QVN_STATUS_OK) { return done; }
                std::memcpy(first + at * stride, &written, (std::min)(stride, sizeof written));
                ++at;
            }
        }
        return QVN_STATUS_OK;
    });
}

void qvn_teletext_page_destroy(qvn_teletext_page* page)
{
    delete page;
}

qvn_status qvn_session_teletext_subscribe(qvn_session* session, uint32_t channel, uint32_t feed, uint32_t cue_address,
    qvn_teletext_function callback, void* user, qvn_teletext_subscription** out)
{
    if (!Arguments().all(session, out) || callback == nullptr) { return QVN_STATUS_INVALID_ARGUMENT; }
    *out = nullptr;
    qvntuner::TeletextFeed asked = qvntuner::TeletextPageChanges{};
    if (feed == QVN_TELETEXT_FEED_CUES) {
        const auto page = address_of(cue_address);
        if (!page) { return QVN_STATUS_INVALID_ARGUMENT; }
        asked = qvntuner::TeletextSubtitleCues{*page};
    } else if (feed != QVN_TELETEXT_FEED_PAGES) {
        return QVN_STATUS_INVALID_ARGUMENT;
    }
    return Boundary(session->log.get()).run("teletext subscription", [&]() -> qvn_status {
        auto sink = std::make_shared<TeletextCallbackSink>(callback, user, session->log);
        auto connected = session->session.teletext_subscribe(channel, asked, sink);
        if (!connected) { return Statuses().of(connected.error()); }
        HandOver().give(out, std::make_unique<qvn_teletext_subscription>(std::move(sink), std::move(*connected), session->log));
        return QVN_STATUS_OK;
    });
}

void qvn_teletext_subscription_destroy(qvn_teletext_subscription* subscription)
{
    delete subscription;
}
