#include "cabi/teletext_records.hpp"

#include <cstdint>
#include <utility>

namespace qvn::cabi {

namespace {

// A flag added to the header needs a bit below.
static_assert(sizeof(qvntuner::TeletextHeaderFlags) == 8);

// Colours and cell flags pass on as they are.
static_assert(std::to_underlying(qvntuner::TeletextColour::black) == QVN_TELETEXT_COLOUR_BLACK);
static_assert(std::to_underlying(qvntuner::TeletextColour::red) == QVN_TELETEXT_COLOUR_RED);
static_assert(std::to_underlying(qvntuner::TeletextColour::green) == QVN_TELETEXT_COLOUR_GREEN);
static_assert(std::to_underlying(qvntuner::TeletextColour::yellow) == QVN_TELETEXT_COLOUR_YELLOW);
static_assert(std::to_underlying(qvntuner::TeletextColour::blue) == QVN_TELETEXT_COLOUR_BLUE);
static_assert(std::to_underlying(qvntuner::TeletextColour::magenta) == QVN_TELETEXT_COLOUR_MAGENTA);
static_assert(std::to_underlying(qvntuner::TeletextColour::cyan) == QVN_TELETEXT_COLOUR_CYAN);
static_assert(std::to_underlying(qvntuner::TeletextColour::white) == QVN_TELETEXT_COLOUR_WHITE);
static_assert(std::to_underlying(qvntuner::TeletextCellFlags::flashing) == QVN_TELETEXT_CELL_FLASHING);
static_assert(std::to_underlying(qvntuner::TeletextCellFlags::boxed) == QVN_TELETEXT_CELL_BOXED);
static_assert(std::to_underlying(qvntuner::TeletextCellFlags::concealed) == QVN_TELETEXT_CELL_CONCEALED);
static_assert(std::to_underlying(qvntuner::TeletextCellFlags::mosaic) == QVN_TELETEXT_CELL_MOSAIC);
static_assert(std::to_underlying(qvntuner::TeletextCellFlags::separated_mosaic) == QVN_TELETEXT_CELL_SEPARATED_MOSAIC);
static_assert(std::to_underlying(qvntuner::TeletextCellFlags::double_height_upper) == QVN_TELETEXT_CELL_DOUBLE_HEIGHT_UPPER);
static_assert(std::to_underlying(qvntuner::TeletextCellFlags::double_height_lower) == QVN_TELETEXT_CELL_DOUBLE_HEIGHT_LOWER);

/// @brief Packs the flags of a header in the bits of the header of the C interface.
uint32_t header_bits_of(const qvntuner::TeletextHeaderFlags& flags) noexcept
{
    const struct { bool set; uint32_t bit; } bits[] = {
        {flags.erase, QVN_TELETEXT_HEADER_ERASE}, {flags.newsflash, QVN_TELETEXT_HEADER_NEWSFLASH}, {flags.subtitle, QVN_TELETEXT_HEADER_SUBTITLE},
        {flags.suppress_header, QVN_TELETEXT_HEADER_SUPPRESS_HEADER}, {flags.update, QVN_TELETEXT_HEADER_UPDATE},
        {flags.interrupted, QVN_TELETEXT_HEADER_INTERRUPTED}, {flags.inhibit_display, QVN_TELETEXT_HEADER_INHIBIT_DISPLAY},
        {flags.serial, QVN_TELETEXT_HEADER_SERIAL}};
    uint32_t packed = 0;
    for (const auto& each : bits) {
        if (each.set) { packed |= each.bit; }
    }
    return packed;
}

} // namespace

uint32_t TeletextRecords::number_of(const qvntuner::TeletextAddress& address) noexcept
{
    return QVN_TELETEXT_ADDRESS(address.magazine(), address.page());
}

qvn_teletext_entry TeletextRecords::of(const qvntuner::TeletextPageEntry& entry) const noexcept
{
    return qvn_teletext_entry{.struct_size = sizeof(qvn_teletext_entry), .address = number_of(entry.address),
        .subcode_count = static_cast<uint32_t>(entry.subcodes.size()), .reserved = 0};
}

qvn_teletext_info TeletextRecords::info_of(const qvntuner::TeletextPage& page) const noexcept
{
    return qvn_teletext_info{.struct_size = sizeof(qvn_teletext_info), .address = number_of(page.address), .subcode = page.subcode,
        .header_flags = header_bits_of(page.flags), .national_option = page.national_option, .has_pts = page.pts ? 1u : 0u,
        .pts = page.pts.value_or(0)};
}

qvn_teletext_cell TeletextRecords::of(const qvntuner::TeletextCell& cell) const noexcept
{
    return qvn_teletext_cell{.struct_size = sizeof(qvn_teletext_cell), .character = static_cast<uint32_t>(cell.character),
        .combining = static_cast<uint32_t>(cell.combining), .foreground = std::to_underlying(cell.foreground),
        .background = std::to_underlying(cell.background), .flags = std::to_underlying(cell.flags)};
}

} // namespace qvn::cabi
