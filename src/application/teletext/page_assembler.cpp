#include "application/teletext/page_assembler.hpp"

#include <utility>

namespace qvn::application::teletext {

namespace {

constexpr std::uint8_t filler_page = 0xFF;
constexpr std::size_t header_bytes = 8;
constexpr unsigned basic_page_function = 0;
constexpr unsigned odd_parity_coding = 0;

} // namespace

void TeletextPageAssembler::packet(const TeletextPacket& packet)
{
    if (packet.magazine < 1 || packet.magazine > magazines_.size()) {
        ++assembly_.ignored_packets;
        return;
    }
    Magazine& magazine = magazines_[packet.magazine - 1U];
    if (packet.row == 0) {
        header(packet);
    } else if (packet.row <= 24) {
        text_row(packet, magazine);
    } else if (packet.row == 26) {
        enhancement(packet, magazine);
    } else if (packet.row == 28) {
        page_designation(packet, magazine);
    } else if (packet.row == 29) {
        magazine_designation(packet, magazine);
    } else {
        ++assembly_.ignored_packets;
    }
}

void TeletextPageAssembler::flush()
{
    for (Magazine& magazine : magazines_) { finish(magazine); }
}

void TeletextPageAssembler::header(const TeletextPacket& packet)
{
    const auto parsed = read_header(packet);
    if (!parsed.has_value()) {
        // The header that would have ended the page in progress is lost; its rows must not join the next page.
        ++assembly_.unreadable_headers;
        finish(magazines_[packet.magazine - 1U]);
        return;
    }
    ++assembly_.headers;
    if (parsed->serial) {
        for (Magazine& each : magazines_) { finish(each); }
    } else {
        finish(magazines_[packet.magazine - 1U]);
    }
    if (parsed->page == filler_page) {
        ++assembly_.filler_headers;
        return;
    }
    Building building{};
    building.content.header = *parsed;
    building.content.rows[0] = packet.data;
    building.content.pts = packet.pts;
    magazines_[packet.magazine - 1U].building = std::move(building);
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
        .national_option = static_cast<std::uint8_t>((((nibble[7] >> 1) & 1U) << 2) | (((nibble[7] >> 2) & 1U) << 1) | ((nibble[7] >> 3) & 1U))};
}
void TeletextPageAssembler::text_row(const TeletextPacket& packet, Magazine& magazine)
{
    if (!magazine.building.has_value()) {
        ++assembly_.orphan_packets;
        return;
    }
    magazine.building->content.rows[packet.row] = packet.data;
}

void TeletextPageAssembler::enhancement(const TeletextPacket& packet, Magazine& magazine)
{
    if (!magazine.building.has_value()) {
        ++assembly_.orphan_packets;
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
        ++assembly_.orphan_packets;
        return;
    }
    const auto code = nibbles_.decode(packet.data[0]);
    if (!code.has_value()) {
        ++assembly_.unreadable_enhancements;
        return;
    }
    if (*code != 0 && *code != 4) {
        ++assembly_.ignored_packets;
        return;
    }
    const auto triplet = first_triplet(packet);
    if (!triplet.has_value()) {
        ++assembly_.unreadable_enhancements;
        return;
    }
    Building& building = *magazine.building;
    if ((*triplet & 0x0FU) != basic_page_function || ((*triplet >> 4) & 0x07U) != odd_parity_coding) {
        building.text = false;
        return;
    }
    const auto sets = static_cast<std::uint8_t>((*triplet >> 7) & 0x7FU);
    (*code == 0 ? building.page_designation : building.page_designation_fallback) = sets;
}

void TeletextPageAssembler::magazine_designation(const TeletextPacket& packet, Magazine& magazine)
{
    const auto code = nibbles_.decode(packet.data[0]);
    if (!code.has_value()) {
        ++assembly_.unreadable_enhancements;
        return;
    }
    if (*code != 0 && *code != 4) {
        ++assembly_.ignored_packets;
        return;
    }
    const auto triplet = first_triplet(packet);
    if (!triplet.has_value()) {
        ++assembly_.unreadable_enhancements;
        return;
    }
    if ((*triplet & 0x7FU) != 0) {
        ++assembly_.ignored_packets;
        return;
    }
    const auto sets = static_cast<std::uint8_t>((*triplet >> 7) & 0x7FU);
    (*code == 0 ? magazine.designation : magazine.designation_fallback) = sets;
}

std::optional<std::uint32_t> TeletextPageAssembler::first_triplet(const TeletextPacket& packet) const
{
    const std::uint32_t word = packet.data[1] | (std::uint32_t{packet.data[2]} << 8) | (std::uint32_t{packet.data[3]} << 16);
    return triplets_.decode(word);
}

void TeletextPageAssembler::finish(Magazine& magazine)
{
    if (!magazine.building.has_value()) { return; }
    Building building = std::move(*magazine.building);
    magazine.building.reset();
    if (!building.text) {
        ++assembly_.non_text_pages;
        return;
    }
    if (building.page_designation.has_value()) {
        building.content.designation = building.page_designation;
    } else if (building.page_designation_fallback.has_value()) {
        building.content.designation = building.page_designation_fallback;
    } else if (magazine.designation.has_value()) {
        building.content.designation = magazine.designation;
    } else {
        building.content.designation = magazine.designation_fallback;
    }
    const TeletextPage page = renderer_.render(building.content, rendering_);
    ++assembly_.pages;
    sink_.page(page);
}

} // namespace qvn::application::teletext