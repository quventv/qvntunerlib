#include "application/programme_map.hpp"

#include <algorithm>
#include <utility>

#include "application/crc32_mpeg.hpp"
#include "application/stream_classifier.hpp"

namespace qvn::application {

namespace {

/// @brief The table identifier of a programme map.
constexpr std::uint8_t map_table_id = 0x02;
/// @brief The bytes of a section from its table identifier to its last section number.
constexpr std::size_t header_size = 8;
/// @brief Where the clock identifier starts in a section.
constexpr std::size_t clock_offset = 8;
/// @brief Where the length of the programme descriptors starts in a section.
constexpr std::size_t program_info_offset = 10;
/// @brief Where the first component entry starts in a section that has no programme descriptors.
constexpr std::size_t first_entry_offset = 12;
/// @brief The bytes of a component entry before its descriptors.
constexpr std::size_t entry_size = 5;
/// @brief The bytes of the checksum that ends a section.
constexpr std::size_t checksum_size = 4;
/// @brief The tag of the descriptor that gives the language of an audio component.
constexpr std::uint8_t audio_language_tag = 0x0A;
/// @brief The tag of the descriptor that gives the language of a subtitle component.
constexpr std::uint8_t subtitling_tag = 0x59;
/// @brief The tag of the descriptor that gives the language of a teletext component.
constexpr std::uint8_t teletext_tag = 0x56;
/// @brief The bytes an adaptation field needs to carry a clock.
constexpr std::size_t clock_field_size = 7;
/// @brief Where the programme number starts in a section.
constexpr std::size_t program_offset = 3;
/// @brief Where the section number is in a section.
constexpr std::size_t section_number_offset = 6;
/// @brief Where the last section number is in a section.
constexpr std::size_t last_section_number_offset = 7;
/// @brief The bytes of a section before the bytes its length counts.
constexpr std::size_t length_prefix_size = 3;
/// @brief The bits of a length byte that belong to the length.
constexpr std::uint8_t length_high_mask = 0x0F;
/// @brief The bits of the version number of a section.
constexpr std::uint8_t version_mask = 0x1F;
/// @brief The reserved bits that go with the high bits of an identifier.
constexpr std::uint8_t reserved_pid_bits = 0xE0;
/// @brief The reserved bits that go with the high bits of a length.
constexpr std::uint8_t reserved_length_bits = 0xF0;
/// @brief The bits that mark a long section with the section length that follows.
constexpr std::uint8_t long_section_bits = 0xB0;
/// @brief The bits that mark a section as the current one.
constexpr std::uint8_t current_section_bits = 0xC1;
/// @brief The flag of the first packet of a section.
constexpr std::uint8_t unit_start_flag = 0x40;
/// @brief The bits that mark a packet that has a payload and no adaptation field.
constexpr std::uint8_t payload_only_bits = 0x10;
/// @brief The bits that mark a packet that has an adaptation field and no payload.
constexpr std::uint8_t adaptation_only_bits = 0x20;
/// @brief Where the flags of the adaptation field are in a packet.
constexpr std::size_t pcr_flags_offset = 5;
/// @brief Where the clock reference starts in a packet.
constexpr std::size_t pcr_offset = 6;
/// @brief The bytes of the clock reference.
constexpr std::size_t pcr_size = 6;
/// @brief The value that fills what is left of a packet.
constexpr std::uint8_t padding_byte = 0xFF;

/// @brief Gets the descriptor tag that carries the language of a class, or none.
/// @param kind The class.
/// @return The tag; zero for a class that declares no language.
std::uint8_t language_tag_of(ComponentClass kind) noexcept
{
    switch (kind) {
    case ComponentClass::audio: return audio_language_tag;
    case ComponentClass::subtitle: return subtitling_tag;
    case ComponentClass::teletext: return teletext_tag;
    case ComponentClass::video:
    case ComponentClass::data: return 0;
    }
    std::unreachable();
}

/// @brief Reads the language of the first descriptor that declares one.
/// @param entry The entry, whose language is set when its descriptors give one.
void read_language(ComponentEntry& entry) noexcept
{
    const auto tag = language_tag_of(entry.kind);
    if (tag == 0) { return; }
    const auto descriptors = entry.descriptors;
    for (std::size_t at = 0; at + 2 <= descriptors.size();) {
        const std::size_t length = descriptors[at + 1];
        if (at + 2 + length > descriptors.size()) { return; }
        if (descriptors[at] == tag && length >= 3) {
            for (std::size_t letter = 0; letter < 3; ++letter) {
                const char each = static_cast<char>(descriptors[at + 2 + letter]);
                entry.language[letter] = each >= 'A' && each <= 'Z' ? static_cast<char>(each + ('a' - 'A')) : each;
            }
            entry.language_size = 3;
            return;
        }
        at += 2 + length;
    }
}

} // namespace

ListedComponent ComponentEntry::listed() const
{
    ListedComponent made;
    made.pid = pid;
    made.stream_type = stream_type;
    made.kind = kind;
    made.language.assign(language.data(), language_size);
    made.descriptors.assign(descriptors.begin(), descriptors.end());
    return made;
}

ProgrammeMapReader::ProgrammeMapReader(std::shared_ptr<Diagnostics> diagnostics) : diagnostics_(std::move(diagnostics)) {}

bool ProgrammeMapReader::read(std::span<const std::uint8_t> section, ProgrammeMap& into) const
{
    into.components.clear();
    if (section.size() < first_entry_offset + checksum_size || section[0] != map_table_id) { return false; }
    // A programme map is one section.
    if (section[section_number_offset] != 0 || section[last_section_number_offset] != 0) {
        diagnostics_->trace("map.section", "A section of a programme map other than the first was set aside.");
        return false;
    }
    into.program = static_cast<std::uint16_t>((section[program_offset] << 8) | section[program_offset + 1]);
    into.clock = static_cast<std::uint16_t>(((section[clock_offset] & domain::pid_high_mask) << 8) | section[clock_offset + 1]);
    const auto program_info = static_cast<std::size_t>(((section[program_info_offset] & length_high_mask) << 8) | section[program_info_offset + 1]);
    const auto end = section.size() - checksum_size;
    if (first_entry_offset + program_info > end) {
        diagnostics_->warning("map.program_info", "A programme map whose programme descriptors overrun it was dropped.");
        return false;
    }
    into.program_descriptors = section.subspan(first_entry_offset, program_info);
    for (std::size_t at = first_entry_offset + program_info; at + entry_size <= end;) {
        const auto info = static_cast<std::size_t>(((section[at + 3] & length_high_mask) << 8) | section[at + 4]);
        if (at + entry_size + info > end) {
            diagnostics_->warning("map.entry", "A programme map whose last entry overruns it was cut there.");
            break;
        }
        ComponentEntry entry;
        entry.stream_type = section[at];
        entry.pid = static_cast<std::uint16_t>(((section[at + 1] & domain::pid_high_mask) << 8) | section[at + 2]);
        entry.descriptors = section.subspan(at + entry_size, info);
        entry.kind = StreamClassifier().of(entry.stream_type, entry.descriptors);
        read_language(entry);
        into.components.push_back(entry);
        at += entry_size + info;
    }
    return true;
}

ProgrammeMapWriter::ProgrammeMapWriter(std::shared_ptr<Diagnostics> diagnostics) : diagnostics_(std::move(diagnostics)) {}

bool ProgrammeMapWriter::compose(const ProgrammeMap& map, std::span<const ComponentEntry> selected)
{
    body_.clear();
    body_.push_back(static_cast<std::uint8_t>(reserved_pid_bits | (map.clock >> 8)));
    body_.push_back(static_cast<std::uint8_t>(map.clock));
    body_.push_back(static_cast<std::uint8_t>(reserved_length_bits | ((map.program_descriptors.size() >> 8) & length_high_mask)));
    body_.push_back(static_cast<std::uint8_t>(map.program_descriptors.size()));
    body_.insert(body_.end(), map.program_descriptors.begin(), map.program_descriptors.end());
    for (const auto& component : selected) {
        body_.push_back(component.stream_type);
        body_.push_back(static_cast<std::uint8_t>(reserved_pid_bits | (component.pid >> 8)));
        body_.push_back(static_cast<std::uint8_t>(component.pid));
        body_.push_back(static_cast<std::uint8_t>(reserved_length_bits | ((component.descriptors.size() >> 8) & length_high_mask)));
        body_.push_back(static_cast<std::uint8_t>(component.descriptors.size()));
        body_.insert(body_.end(), component.descriptors.begin(), component.descriptors.end());
    }
    if (body_ == last_body_) { return false; }
    if (!last_body_.empty()) { version_ = static_cast<std::uint8_t>((version_ + 1) & version_mask); }
    last_body_.swap(body_);
    return true;
}

void ProgrammeMapWriter::write(std::uint16_t pid, std::uint16_t program, std::vector<std::uint8_t>& out)
{
    // Pointer field, then header, body and checksum.
    payload_.clear();
    payload_.push_back(0);
    payload_.push_back(map_table_id);
    const auto length = header_size - length_prefix_size + last_body_.size() + checksum_size;
    payload_.push_back(static_cast<std::uint8_t>(long_section_bits | ((length >> 8) & length_high_mask)));
    payload_.push_back(static_cast<std::uint8_t>(length));
    payload_.push_back(static_cast<std::uint8_t>(program >> 8));
    payload_.push_back(static_cast<std::uint8_t>(program));
    payload_.push_back(static_cast<std::uint8_t>(current_section_bits | (version_ << 1)));
    payload_.push_back(0);
    payload_.push_back(0);
    payload_.insert(payload_.end(), last_body_.begin(), last_body_.end());
    const auto crc = Crc32Mpeg().of(std::span<const std::uint8_t>(payload_).subspan(1));
    for (int shift = 24; shift >= 0; shift -= 8) { payload_.push_back(static_cast<std::uint8_t>(crc >> shift)); }
    constexpr std::size_t room = domain::transport_packet_size - domain::transport_header_size;
    for (std::size_t at = 0; at < payload_.size(); at += room) {
        const auto count = (std::min)(payload_.size() - at, room);
        out.push_back(domain::transport_sync_byte);
        out.push_back(static_cast<std::uint8_t>((at == 0 ? unit_start_flag : 0x00) | (pid >> 8)));
        out.push_back(static_cast<std::uint8_t>(pid));
        out.push_back(static_cast<std::uint8_t>(payload_only_bits | (counter_++ & domain::continuity_counter_mask)));
        out.insert(out.end(), payload_.begin() + static_cast<std::ptrdiff_t>(at), payload_.begin() + static_cast<std::ptrdiff_t>(at + count));
        out.insert(out.end(), room - count, padding_byte);
    }
    diagnostics_->trace("map.written", "A programme map of {} bytes was written at version {}.", payload_.size(), version_);
}

void ClockPacketWriter::write(Packet packet, std::vector<std::uint8_t>& out) const
{
    const auto header = domain::TransportPacketHeader::parse(packet);
    if (!header || !header->has_adaptation_field() || packet[4] < clock_field_size || (packet[pcr_flags_offset] & domain::adaptation_pcr_flag) == 0) { return; }
    const auto first = out.size();
    out.resize(first + domain::transport_packet_size, padding_byte);
    const std::span<std::uint8_t> clock(out.data() + first, domain::transport_packet_size);
    clock[0] = domain::transport_sync_byte;
    clock[1] = static_cast<std::uint8_t>(packet[1] & domain::pid_high_mask);
    clock[2] = packet[2];
    clock[3] = adaptation_only_bits;
    clock[4] = static_cast<std::uint8_t>(domain::transport_packet_size - domain::transport_header_size - 1);
    clock[pcr_flags_offset] = static_cast<std::uint8_t>(packet[pcr_flags_offset] & (domain::adaptation_pcr_flag | domain::adaptation_discontinuity_flag));
    std::copy_n(packet.begin() + pcr_offset, pcr_size, clock.begin() + pcr_offset);
}

} // namespace qvn::application