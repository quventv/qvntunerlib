#include "application/component_filter.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <utility>

namespace qvn::application {

namespace {

constexpr std::size_t packet_size = 188;
constexpr std::size_t payload_start = 4;
constexpr std::uint8_t sync_byte = 0x47;
constexpr std::uint16_t table_of_programmes_pid = 0;
constexpr std::uint8_t map_table_id = 0x02;
constexpr std::uint8_t stuffing_byte = 0xFF;

constexpr std::array<std::uint32_t, 256> make_crc_table() noexcept
{
    std::array<std::uint32_t, 256> table{};
    for (std::uint32_t index = 0; index < 256; ++index) {
        std::uint32_t value = index << 24;
        for (int bit = 0; bit < 8; ++bit) { value = (value << 1) ^ ((value & 0x80000000U) != 0 ? 0x04C11DB7U : 0U); }
        table[index] = value;
    }
    return table;
}

constexpr auto crc_table = make_crc_table();

std::uint32_t crc_of(std::span<const std::uint8_t> bytes) noexcept
{
    std::uint32_t crc = 0xFFFFFFFFU;
    for (const auto byte : bytes) { crc = (crc << 8) ^ crc_table[((crc >> 24) ^ byte) & 0xFF]; }
    return crc;
}

std::uint16_t pid_of(std::span<const std::uint8_t> packet) noexcept
{
    return static_cast<std::uint16_t>(((packet[1] & 0x1F) << 8) | packet[2]);
}

bool starts_unit(std::span<const std::uint8_t> packet) noexcept
{
    return (packet[1] & 0x40) != 0;
}

/// @brief Gets where the payload of a packet starts, or the packet size when it has none.
std::size_t payload_of(std::span<const std::uint8_t> packet) noexcept
{
    const auto control = (packet[3] >> 4) & 0x3;
    if ((control & 0x1) == 0) { return packet_size; }
    if ((control & 0x2) == 0) { return payload_start; }
    return (std::min)(packet_size, payload_start + 1 + static_cast<std::size_t>(packet[4]));
}

ComponentClass class_of(std::uint8_t stream_type, std::span<const std::uint8_t> descriptors) noexcept
{
    switch (stream_type) {
    case 0x01: case 0x02: case 0x10: case 0x1B: case 0x24: return ComponentClass::video;
    case 0x03: case 0x04: case 0x0F: case 0x11: case 0x81: case 0x87: return ComponentClass::audio;
    case 0x06: break;
    default: return ComponentClass::data;
    }
    for (std::size_t at = 0; at + 2 <= descriptors.size(); at += 2 + descriptors[at + 1]) {
        switch (descriptors[at]) {
        case 0x56: return ComponentClass::teletext;
        case 0x59: return ComponentClass::subtitle;
        case 0x6A: case 0x7A: case 0x7B: case 0x7C: return ComponentClass::audio;
        default: break;
        }
    }
    return ComponentClass::data;
}

std::string language_of(ComponentClass kind, std::span<const std::uint8_t> descriptors)
{
    std::uint8_t wanted = 0;
    switch (kind) {
    case ComponentClass::audio: wanted = 0x0A; break;
    case ComponentClass::subtitle: wanted = 0x59; break;
    case ComponentClass::teletext: wanted = 0x56; break;
    case ComponentClass::video:
    case ComponentClass::data: return {};
    }
    for (std::size_t at = 0; at + 2 <= descriptors.size(); at += 2 + descriptors[at + 1]) {
        if (descriptors[at] == wanted && descriptors[at + 1] >= 3 && at + 5 <= descriptors.size()) {
            std::string language(reinterpret_cast<const char*>(&descriptors[at + 2]), 3);
            std::ranges::transform(language, language.begin(), [](char letter) { return letter >= 'A' && letter <= 'Z' ? static_cast<char>(letter + 32) : letter; });
            return language;
        }
    }
    return {};
}

} // namespace

/// @brief What a programme map says, read from one whole section.
struct ComponentFilter::Map {
    std::uint16_t program = 0;
    std::uint16_t clock = 0;
    std::vector<std::uint8_t> program_descriptors;
    std::vector<ListedComponent> components;
};

ComponentFilter::ComponentFilter(std::unique_ptr<ServiceFilter> inner, ComponentPicks picks, std::shared_ptr<Diagnostics> diagnostics)
    : inner_(std::move(inner)), picks_(std::move(picks)), diagnostics_(std::move(diagnostics))
{
}

std::vector<ListedComponent> ComponentFilter::listed() const
{
    const std::scoped_lock lock(mutex_);
    return listed_;
}

void ComponentFilter::filter(std::span<const std::uint8_t> packets, std::vector<std::uint8_t>& kept)
{
    if (picks_.all()) {
        const auto from = kept.size();
        inner_->filter(packets, kept);
        watch(std::span<const std::uint8_t>(kept).subspan(from));
        return;
    }
    staged_.clear();
    inner_->filter(packets, staged_);
    for (std::size_t at = 0; at + packet_size <= staged_.size(); at += packet_size) {
        take(std::span<const std::uint8_t>(staged_).subspan(at, packet_size), kept);
    }
}

void ComponentFilter::take(std::span<const std::uint8_t> packet, std::vector<std::uint8_t>& kept)
{
    if (packet[0] != sync_byte) { return; }
    const auto pid = pid_of(packet);
    if (pid == table_of_programmes_pid) {
        take_table_of_programmes(packet);
        kept.insert(kept.end(), packet.begin(), packet.end());
        return;
    }
    if (map_pid_ && pid == *map_pid_) {
        for (auto& map : read_maps(packet)) { apply(std::move(map), &kept); }
        return;
    }
    if (all_.empty()) { return; }
    if (std::ranges::find(dropped_, pid) != dropped_.end()) {
        if (clock_only_ && clock_pid_ && pid == *clock_pid_) { write_clock(packet, kept); }
        return;
    }
    kept.insert(kept.end(), packet.begin(), packet.end());
}

void ComponentFilter::take_table_of_programmes(std::span<const std::uint8_t> packet)
{
    if (!starts_unit(packet)) { return; }
    const auto start = payload_of(packet);
    if (start >= packet_size) { return; }
    if (start + 1 + static_cast<std::size_t>(packet[start]) >= packet_size) { return; }
    const auto section = packet.subspan(start + 1 + packet[start]);
    if (section.size() < 12 || section[0] != 0x00) { return; }
    const auto length = static_cast<std::size_t>(((section[1] & 0x0F) << 8) | section[2]);
    if (length < 9 || 3 + length > section.size()) { return; }
    for (std::size_t at = 8; at + 4 <= 3 + length - 4; at += 4) {
        const auto program = static_cast<std::uint16_t>((section[at] << 8) | section[at + 1]);
        if (program != 0) {
            map_pid_ = static_cast<std::uint16_t>(((section[at + 2] & 0x1F) << 8) | section[at + 3]);
            return;
        }
    }
}

void ComponentFilter::watch(std::span<const std::uint8_t> packets)
{
    for (std::size_t at = 0; at + packet_size <= packets.size(); at += packet_size) {
        const auto packet = packets.subspan(at, packet_size);
        if (packet[0] != sync_byte) { continue; }
        const auto pid = pid_of(packet);
        if (pid == table_of_programmes_pid) {
            take_table_of_programmes(packet);
        } else if (map_pid_ && pid == *map_pid_) {
            for (auto& map : read_maps(packet)) { apply(std::move(map), nullptr); }
        }
    }
}

std::vector<ComponentFilter::Map> ComponentFilter::read_maps(std::span<const std::uint8_t> packet)
{
    std::vector<Map> maps;
    const auto start = payload_of(packet);
    if (start >= packet_size) { return maps; }
    const auto payload = packet.subspan(start);
    if (starts_unit(packet)) {
        const auto pointer = static_cast<std::size_t>(payload[0]);
        if (1 + pointer > payload.size()) {
            section_.clear();
            return maps;
        }
        if (!section_.empty() && pointer > 0) {
            section_.insert(section_.end(), payload.begin() + 1, payload.begin() + 1 + static_cast<std::ptrdiff_t>(pointer));
            if (auto finished = parse_section()) { maps.push_back(std::move(*finished)); }
        }
        section_.assign(payload.begin() + 1 + static_cast<std::ptrdiff_t>(pointer), payload.end());
    } else if (!section_.empty()) {
        section_.insert(section_.end(), payload.begin(), payload.end());
    } else {
        return maps;
    }
    if (auto finished = parse_section()) { maps.push_back(std::move(*finished)); }
    return maps;
}

std::optional<ComponentFilter::Map> ComponentFilter::parse_section()
{
    if (section_.empty()) { return std::nullopt; }
    if (section_[0] == stuffing_byte) {
        section_.clear();
        return std::nullopt;
    }
    if (section_.size() < 3) { return std::nullopt; }
    const auto length = static_cast<std::size_t>(((section_[1] & 0x0F) << 8) | section_[2]);
    if (section_[0] != map_table_id || length < 13 || length > 1021) {
        if (diagnostics_) { diagnostics_->warning("component_filter.map_malformed", "A programme map with table {} and length {} was dropped.", section_[0], length); }
        section_.clear();
        return std::nullopt;
    }
    if (section_.size() < 3 + length) { return std::nullopt; }
    const std::span<const std::uint8_t> whole(section_.data(), 3 + length);
    if (crc_of(whole) != 0) {
        if (diagnostics_) { diagnostics_->warning("component_filter.map_checksum", "A programme map of {} bytes failed its checksum and was dropped.", whole.size()); }
        section_.clear();
        return std::nullopt;
    }
    Map map;
    map.program = static_cast<std::uint16_t>((whole[3] << 8) | whole[4]);
    map.clock = static_cast<std::uint16_t>(((whole[8] & 0x1F) << 8) | whole[9]);
    const auto program_info = static_cast<std::size_t>(((whole[10] & 0x0F) << 8) | whole[11]);
    const auto end = whole.size() - 4;
    if (12 + program_info > end) {
        if (diagnostics_) { diagnostics_->warning("component_filter.map_malformed", "A programme map whose program descriptors overrun it was dropped."); }
        section_.clear();
        return std::nullopt;
    }
    map.program_descriptors.assign(whole.begin() + 12, whole.begin() + 12 + static_cast<std::ptrdiff_t>(program_info));
    for (std::size_t at = 12 + program_info; at + 5 <= end;) {
        const auto info = static_cast<std::size_t>(((whole[at + 3] & 0x0F) << 8) | whole[at + 4]);
        if (at + 5 + info > end) {
            if (diagnostics_) { diagnostics_->warning("component_filter.map_malformed", "A programme map whose last entry overruns it was cut there."); }
            break;
        }
        ListedComponent component;
        component.stream_type = whole[at];
        component.pid = static_cast<std::uint16_t>(((whole[at + 1] & 0x1F) << 8) | whole[at + 2]);
        component.descriptors.assign(whole.begin() + static_cast<std::ptrdiff_t>(at + 5), whole.begin() + static_cast<std::ptrdiff_t>(at + 5 + info));
        component.kind = class_of(component.stream_type, component.descriptors);
        component.language = language_of(component.kind, component.descriptors);
        map.components.push_back(std::move(component));
        at += 5 + info;
    }
    section_.clear();
    return map;
}
void ComponentFilter::apply(Map map, std::vector<std::uint8_t>* kept)
{
    all_ = map.components;
    clock_pid_ = map.clock;
    if (picks_.all()) {
        const std::scoped_lock lock(mutex_);
        listed_ = all_;
        return;
    }
    std::vector<ListedComponent> selected;
    dropped_.clear();
    for (const auto& component : all_) {
        if (picks_.matches(component)) { selected.push_back(component); } else { dropped_.push_back(component.pid); }
    }
    clock_only_ = std::ranges::none_of(selected, [&](const ListedComponent& component) { return component.pid == map.clock; });
    map.components = selected;
    if (diagnostics_) {
        for (const auto pid : dropped_) { diagnostics_->trace("component_filter.dropped", "The packets of identifier {} are dropped.", pid); }
    }
    if (diagnostics_) { diagnostics_->debug("component_filter.map_read", "The programme map names {} components and {} are kept.", all_.size(), selected.size()); }
    if (kept != nullptr) { write_map(map, *kept); }
    const std::scoped_lock lock(mutex_);
    listed_ = std::move(selected);
}
void ComponentFilter::write_map(const Map& map, std::vector<std::uint8_t>& kept)
{
    std::vector<std::uint8_t> body;
    body.push_back(static_cast<std::uint8_t>(map.clock >> 8 | 0xE0));
    body.push_back(static_cast<std::uint8_t>(map.clock));
    body.push_back(static_cast<std::uint8_t>(0xF0 | ((map.program_descriptors.size() >> 8) & 0x0F)));
    body.push_back(static_cast<std::uint8_t>(map.program_descriptors.size()));
    body.insert(body.end(), map.program_descriptors.begin(), map.program_descriptors.end());
    for (const auto& component : map.components) {
        body.push_back(component.stream_type);
        body.push_back(static_cast<std::uint8_t>(0xE0 | (component.pid >> 8)));
        body.push_back(static_cast<std::uint8_t>(component.pid));
        body.push_back(static_cast<std::uint8_t>(0xF0 | ((component.descriptors.size() >> 8) & 0x0F)));
        body.push_back(static_cast<std::uint8_t>(component.descriptors.size()));
        body.insert(body.end(), component.descriptors.begin(), component.descriptors.end());
    }
    if (body != last_body_) {
        if (!last_body_.empty()) {
            version_ = static_cast<std::uint8_t>((version_ + 1) & 0x1F);
            if (diagnostics_) { diagnostics_->info("component_filter.map_changed", "The kept components changed and the map is now at version {}.", version_); }
        }
        last_body_ = body;
    }
    std::vector<std::uint8_t> section{map_table_id, 0, 0, static_cast<std::uint8_t>(map.program >> 8), static_cast<std::uint8_t>(map.program),
        static_cast<std::uint8_t>(0xC1 | (version_ << 1)), 0, 0};
    section.insert(section.end(), body.begin(), body.end());
    const auto length = section.size() - 3 + 4;
    section[1] = static_cast<std::uint8_t>(0xB0 | ((length >> 8) & 0x0F));
    section[2] = static_cast<std::uint8_t>(length);
    const auto crc = crc_of(section);
    for (int shift = 24; shift >= 0; shift -= 8) { section.push_back(static_cast<std::uint8_t>(crc >> shift)); }
    std::vector<std::uint8_t> payload{0};
    payload.insert(payload.end(), section.begin(), section.end());
    bool first = true;
    for (std::size_t at = 0; at < payload.size(); at += packet_size - payload_start) {
        std::array<std::uint8_t, packet_size> packet;
        packet.fill(0xFF);
        packet[0] = sync_byte;
        packet[1] = static_cast<std::uint8_t>((first ? 0x40 : 0x00) | (*map_pid_ >> 8));
        packet[2] = static_cast<std::uint8_t>(*map_pid_);
        packet[3] = static_cast<std::uint8_t>(0x10 | (map_counter_++ & 0x0F));
        const auto count = (std::min)(payload.size() - at, packet_size - payload_start);
        std::copy_n(payload.begin() + static_cast<std::ptrdiff_t>(at), count, packet.begin() + payload_start);
        kept.insert(kept.end(), packet.begin(), packet.end());
        first = false;
    }
}

void ComponentFilter::write_clock(std::span<const std::uint8_t> packet, std::vector<std::uint8_t>& kept) const
{
    const auto control = (packet[3] >> 4) & 0x3;
    if ((control & 0x2) == 0 || packet[4] < 7 || (packet[5] & 0x10) == 0) { return; }
    std::array<std::uint8_t, packet_size> clock;
    clock.fill(0xFF);
    clock[0] = sync_byte;
    clock[1] = static_cast<std::uint8_t>(packet[1] & 0x1F);
    clock[2] = packet[2];
    clock[3] = static_cast<std::uint8_t>(0x20 | (clock_counter_ & 0x0F));
    clock[4] = packet_size - payload_start - 1;
    clock[5] = static_cast<std::uint8_t>(packet[5] & 0x10);
    std::copy_n(packet.begin() + 6, 6, clock.begin() + 6);
    kept.insert(kept.end(), clock.begin(), clock.end());
}

} // namespace qvn::application