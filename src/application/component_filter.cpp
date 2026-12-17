#include "application/component_filter.hpp"

#include <algorithm>
#include <cstddef>
#include <utility>

#include "application/silent_diagnostics.hpp"

namespace qvn::application {

namespace {

/// @brief The packet identifier of the table of programmes.
constexpr std::uint16_t table_of_programmes_pid = 0;
/// @brief The table identifier of the table of programmes.
constexpr std::uint8_t table_of_programmes_id = 0x00;
/// @brief The table identifier of a programme map.
constexpr std::uint8_t map_id = 0x02;
/// @brief Where the entries of the table of programmes start in a section, in bytes.
constexpr std::size_t programme_entries_offset = 8;
/// @brief The size of one entry of the table of programmes, in bytes.
constexpr std::size_t programme_entry_size = 4;
/// @brief The size of the checksum that ends a section, in bytes.
constexpr std::size_t checksum_size = 4;

/// @brief Gives the port a filter writes to.
/// @param diagnostics The port given, or null.
/// @return The port given, or one that writes nothing.
std::shared_ptr<Diagnostics> required(std::shared_ptr<Diagnostics> diagnostics)
{
    return diagnostics ? std::move(diagnostics) : std::make_shared<SilentDiagnostics>();
}

} // namespace

ComponentFilter::ComponentFilter(std::unique_ptr<ServiceFilter> inner, ComponentPicks picks, std::shared_ptr<Diagnostics> diagnostics)
    : inner_(std::move(inner)), picks_(std::move(picks)), diagnostics_(required(std::move(diagnostics))),
      programmes_(table_of_programmes_id, "table of programmes", diagnostics_), maps_(map_id, "programme map", diagnostics_), map_reader_(diagnostics_),
      map_writer_(diagnostics_)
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
    for (std::size_t at = 0; at + domain::transport_packet_size <= staged_.size(); at += domain::transport_packet_size) {
        take(Packet(staged_.data() + at, domain::transport_packet_size), kept);
    }
}

void ComponentFilter::watch(std::span<const std::uint8_t> packets)
{
    for (std::size_t at = 0; at + domain::transport_packet_size <= packets.size(); at += domain::transport_packet_size) {
        const Packet packet(packets.data() + at, domain::transport_packet_size);
        const auto header = domain::TransportPacketHeader::parse(packet);
        if (!header) { continue; }
        if (header->pid() == table_of_programmes_pid) {
            read_programmes(packet);
        } else if (map_pid_ && header->pid() == *map_pid_) {
            const auto count = maps_.feed(packet);
            for (std::size_t index = 0; index < count; ++index) { apply(maps_.section(index), nullptr); }
        }
    }
}

void ComponentFilter::take(Packet packet, std::vector<std::uint8_t>& kept)
{
    const auto header = domain::TransportPacketHeader::parse(packet);
    if (!header) { return; }
    const auto pid = header->pid();
    if (pid == table_of_programmes_pid) {
        read_programmes(packet);
        kept.insert(kept.end(), packet.begin(), packet.end());
        return;
    }
    if (map_pid_ && pid == *map_pid_) {
        const auto count = maps_.feed(packet);
        for (std::size_t index = 0; index < count; ++index) { apply(maps_.section(index), &kept); }
        return;
    }
    if (!map_known_) { return; }
    if (passing_.test(pid)) {
        kept.insert(kept.end(), packet.begin(), packet.end());
    } else if (clock_only_ && clock_pid_ && pid == *clock_pid_) {
        clock_writer_.write(packet, kept);
    }
}

void ComponentFilter::read_programmes(Packet packet)
{
    const auto count = programmes_.feed(packet);
    for (std::size_t index = 0; index < count; ++index) {
        const auto section = programmes_.section(index);
        for (std::size_t at = programme_entries_offset; at + programme_entry_size <= section.size() - checksum_size; at += programme_entry_size) {
            const auto program = static_cast<std::uint16_t>((section[at] << 8) | section[at + 1]);
            if (program == 0) { continue; }
            const auto pid = static_cast<std::uint16_t>(((section[at + 2] & domain::pid_high_mask) << 8) | section[at + 3]);
            if (map_pid_ != pid) {
                if (map_pid_) { diagnostics_->info("component_filter.map_moved", "The programme map moved to identifier {}.", pid); }
                forget_map();
                map_pid_ = pid;
            }
            return;
        }
    }
}

void ComponentFilter::forget_map()
{
    maps_.reset();
    passing_.reset();
    map_known_ = false;
    clock_only_ = false;
    clock_pid_.reset();
    const std::scoped_lock lock(mutex_);
    listed_.clear();
}

void ComponentFilter::apply(std::span<const std::uint8_t> section, std::vector<std::uint8_t>* kept)
{
    if (!map_reader_.read(section, map_)) { return; }
    selected_.clear();
    for (const auto& entry : map_.components) {
        if (picks_.matches(entry.facts())) { selected_.push_back(entry); }
    }
    const bool first = !map_known_;
    map_known_ = true;
    clock_pid_ = map_.clock;
    const bool changed = map_writer_.compose(map_, selected_);
    diagnostics_->trace("component_filter.map_read", "A programme map of {} components was read and {} are kept.", map_.components.size(), selected_.size());
    if (!picks_.all()) {
        passing_.reset();
        for (const auto& entry : selected_) { passing_.set(entry.pid); }
        const auto on_clock = [this](const ComponentEntry& entry) { return entry.pid == map_.clock; };
        const bool clock_listed = std::ranges::any_of(map_.components, on_clock);
        clock_only_ = clock_listed && !std::ranges::any_of(selected_, on_clock);
        // An unlisted clock is the stream's own and passes whole.
        if (!clock_listed) { passing_.set(map_.clock); }
        if (kept != nullptr && map_pid_) { map_writer_.write(*map_pid_, map_.program, *kept); }
    }
    if (first) {
        diagnostics_->info("component_filter.first_map", "The first programme map names {} components and {} are kept.", map_.components.size(), selected_.size());
    } else if (changed) {
        diagnostics_->debug("component_filter.map_changed", "The programme map changed: it names {} components and {} are kept.", map_.components.size(), selected_.size());
    }
    if (first || changed) {
        std::vector<ListedComponent> now;
        now.reserve(selected_.size());
        for (const auto& entry : selected_) { now.push_back(entry.listed()); }
        const std::scoped_lock lock(mutex_);
        listed_ = std::move(now);
    }
}

} // namespace qvn::application