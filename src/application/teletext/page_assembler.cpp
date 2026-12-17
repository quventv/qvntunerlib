#include "application/teletext/page_assembler.hpp"

#include <algorithm>
#include <string_view>
#include <utility>

namespace qvn::application::teletext {

namespace {

/// @brief The site of the lines of the assembler.
constexpr std::string_view site = "teletext.assembler";
/// @brief The page number that marks a header as a filler.
constexpr std::uint8_t filler_page = 0xFF;
/// @brief The bytes of a header that hold its page address and control bits.
constexpr std::size_t header_bytes = 8;
/// @brief The page function of a basic page of text.
constexpr unsigned basic_page_function = 0;
/// @brief The coding of a page whose rows carry odd parity characters.
constexpr unsigned odd_parity_coding = 0;
/// @brief The designation code of the packet X/28/0 or M/29/0.
constexpr std::uint8_t primary_designation_code = 0;
/// @brief The designation code of the packet X/28/4 or M/29/4.
constexpr std::uint8_t fallback_designation_code = 4;

/// @brief Reads the character set designation from the first triplet of a designation packet: bits 8 to 14.
/// @param triplet The first triplet.
/// @return The seven bits.
constexpr std::uint8_t designated_sets(std::uint32_t triplet) noexcept
{
    return static_cast<std::uint8_t>((triplet >> 7) & 0x7FU);
}

/// @brief Reads the national option from the last nibble of a header, which sends C12, C13 and C14 as its bits 1 to 3.
/// @param nibble The nibble.
/// @return The three bits with C12 as the most significant.
constexpr std::uint8_t national_option_of(std::uint8_t nibble) noexcept
{
    return static_cast<std::uint8_t>((((nibble >> 1) & 1U) << 2) | (((nibble >> 2) & 1U) << 1) | ((nibble >> 3) & 1U));
}

} // namespace

void TeletextPageAssembler::packet(const TeletextPacket& packet)
{
    if (packet.magazine < 1 || packet.magazine > magazines_.size()) {
        ++assembly_.ignored_packets;
        diagnostics_.trace(site, "A packet of magazine {} was left out ({} left out so far).", static_cast<unsigned>(packet.magazine), assembly_.ignored_packets);
        return;
    }
    const auto kind = std::ranges::find_if(kinds, [&packet](const PacketKind& each) { return packet.row >= each.first_row && packet.row <= each.last_row; });
    if (kind == kinds.end()) {
        ++assembly_.ignored_packets;
        diagnostics_.trace(site, "A packet of row {} was left out ({} left out so far).", static_cast<unsigned>(packet.row), assembly_.ignored_packets);
        return;
    }
    (this->*kind->handler)(packet, magazines_[packet.magazine - 1U]);
}

void TeletextPageAssembler::flush()
{
    for (Magazine& magazine : magazines_) { finish(magazine); }
}

void TeletextPageAssembler::header(const TeletextPacket& packet, Magazine& magazine)
{
    const auto parsed = read_header(packet);
    if (!parsed.has_value()) {
        // Its rows must not join the next page.
        ++assembly_.unreadable_headers;
        diagnostics_.debug(site, "A header of magazine {} could not be read; its page in progress is closed ({} unreadable so far).",
            static_cast<unsigned>(packet.magazine), assembly_.unreadable_headers);
        finish(magazine);
        return;
    }
    ++assembly_.headers;
    if (parsed->serial) {
        for (Magazine& each : magazines_) { finish(each); }
    } else {
        finish(magazine);
    }
    if (parsed->page == filler_page) {
        ++assembly_.filler_headers;
        diagnostics_.trace(site, "A filler header of magazine {} ended its page.", static_cast<unsigned>(packet.magazine));
        return;
    }
    magazine.building = Building{};
    Building& building = *magazine.building;
    building.content.header = *parsed;
    building.content.rows[0] = packet.data;
    building.content.pts = packet.pts;
}

std::optional<TeletextPageHeader> TeletextPageAssembler::read_header(const TeletextPacket& packet) const
{
    std::array<std::uint8_t, header_bytes> nibble{};
    for (std::size_t at = 0; at < header_bytes; ++at) {
        const auto read = nibbles_.decode(packet.data[at]);
        if (!read.has_value()) { return std::nullopt; }
        nibble[at] = *read;
    }
    return TeletextPageHeader{.magazine = packet.magazine,
        .page = static_cast<std::uint8_t>((nibble[1] << 4) | nibble[0]),
        .subcode = static_cast<std::uint16_t>(nibble[2] | ((nibble[3] & 7U) << 4) | (unsigned{nibble[4]} << 8) | ((nibble[5] & 3U) << 12)),
        .erase = (nibble[3] & 8U) != 0,
        .newsflash = (nibble[5] & 4U) != 0,
        .subtitle = (nibble[5] & 8U) != 0,
        .suppress_header = (nibble[6] & 1U) != 0,
        .update = (nibble[6] & 2U) != 0,
        .interrupted = (nibble[6] & 4U) != 0,
        .inhibit_display = (nibble[6] & 8U) != 0,
        .serial = (nibble[7] & 1U) != 0,
        .national_option = national_option_of(nibble[7])};
}

void TeletextPageAssembler::text_row(const TeletextPacket& packet, Magazine& magazine)
{
    if (!magazine.building.has_value()) {
        note_orphan(packet);
        return;
    }
    magazine.building->content.rows[packet.row] = packet.data;
}

void TeletextPageAssembler::enhancement(const TeletextPacket& packet, Magazine& magazine)
{
    if (!magazine.building.has_value()) {
        note_orphan(packet);
        return;
    }
    const auto code = nibbles_.decode(packet.data[0]);
    if (!code.has_value() || *code >= TeletextPageContent::enhancement_count) {
        ++assembly_.unreadable_enhancements;
        return;
    }
    magazine.building->content.enhancements[*code] = packet.data;
}

void TeletextPageAssembler::page_designation(const TeletextPacket& packet, Magazine& magazine)
{
    if (!magazine.building.has_value()) {
        note_orphan(packet);
        return;
    }
    const auto read = read_designation(packet);
    if (!read.has_value()) { return; }
    Building& building = *magazine.building;
    if ((read->triplet & 0x0FU) != basic_page_function || ((read->triplet >> 4) & 0x07U) != odd_parity_coding) {
        building.text = false;
        return;
    }
    (read->code == primary_designation_code ? building.page_designation : building.page_designation_fallback) = designated_sets(read->triplet);
}

void TeletextPageAssembler::magazine_designation(const TeletextPacket& packet, Magazine& magazine)
{
    const auto read = read_designation(packet);
    if (!read.has_value()) { return; }
    if ((read->triplet & 0x7FU) != 0) {
        ++assembly_.ignored_packets;
        return;
    }
    (read->code == primary_designation_code ? magazine.designation : magazine.designation_fallback) = designated_sets(read->triplet);
}

void TeletextPageAssembler::note_orphan(const TeletextPacket& packet)
{
    ++assembly_.orphan_packets;
    diagnostics_.trace(site, "A packet of row {} of magazine {} had no page to join ({} orphans so far).", static_cast<unsigned>(packet.row),
        static_cast<unsigned>(packet.magazine), assembly_.orphan_packets);
}

std::optional<TeletextPageAssembler::Designation> TeletextPageAssembler::read_designation(const TeletextPacket& packet)
{
    const auto code = nibbles_.decode(packet.data[0]);
    if (!code.has_value()) {
        ++assembly_.unreadable_enhancements;
        return std::nullopt;
    }
    if (*code != primary_designation_code && *code != fallback_designation_code) {
        ++assembly_.ignored_packets;
        return std::nullopt;
    }
    const auto triplet = first_triplet(packet);
    if (!triplet.has_value()) {
        ++assembly_.unreadable_enhancements;
        return std::nullopt;
    }
    return Designation{*code, *triplet};
}

std::optional<std::uint32_t> TeletextPageAssembler::first_triplet(const TeletextPacket& packet) const
{
    const std::uint32_t word = packet.data[1] | (std::uint32_t{packet.data[2]} << 8) | (std::uint32_t{packet.data[3]} << 16);
    return triplets_.decode(word);
}

void TeletextPageAssembler::finish(Magazine& magazine)
{
    if (!magazine.building.has_value()) { return; }
    Building building = *magazine.building;
    magazine.building.reset();
    const TeletextPageHeader& header = building.content.header;
    if (!building.text) {
        ++assembly_.non_text_pages;
        diagnostics_.debug(site, "Page {}{:02x} sub-code {:04x} is not a text page and was dropped.", static_cast<unsigned>(header.magazine),
            static_cast<unsigned>(header.page), static_cast<unsigned>(header.subcode));
        return;
    }
    building.content.designation = building.page_designation.or_else([&] { return building.page_designation_fallback; })
                                      .or_else([&] { return magazine.designation; })
                                      .or_else([&] { return magazine.designation_fallback; });
    const TeletextPage page = renderer_.render(building.content, rendering_);
    ++assembly_.pages;
    diagnostics_.debug(site, "Page {}{:02x} sub-code {:04x} was completed ({} pages so far).", static_cast<unsigned>(header.magazine),
        static_cast<unsigned>(header.page), static_cast<unsigned>(header.subcode), assembly_.pages);
    sink_.page(page);
}

} // namespace qvn::application::teletext