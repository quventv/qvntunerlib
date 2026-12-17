#pragma once

#include <bitset>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <vector>

#include "application/component_pick.hpp"
#include "application/diagnostics.hpp"
#include "application/programme_map.hpp"
#include "application/psi_section_reader.hpp"
#include "application/reception.hpp"
#include "domain/packet_id.hpp"

namespace qvn::application {

/// @brief Keeps the components of the service that a list of picks keeps, and rewrites the programme map to name only them.
/// @details It decorates the filter that cuts one service out of a multiplex, so it reads that filter's packets: the table of
/// programmes that names the service alone, its programme map and its components. The tables are put back by a section reader that
/// refuses a damaged one, the map is read and written by a reader and a writer of its own, and the packets of the clock by a third,
/// so this class only decides what passes. A packet of a component that is not kept is dropped, and so is a packet of an identifier the
/// map does not name; the packets of the clock are kept, and when the component that carries the clock is not kept they are reduced to
/// the adaptation field with the clock. Until the map has been read nothing but the tables passes. A list that picks everything passes
/// everything and only lists the components.
/// @details Substitutable for the filter it wraps because it takes and gives the same packets and keeps the same promise: whole
/// packets of one service, in order. It adds behaviour to one object, which is what a decorator is for, and no backend has to know it.
class ComponentFilter final : public ServiceFilter {
public:
    /// @brief Makes the filter.
    /// @param inner The filter of the service; not null.
    /// @param picks What to keep; the default keeps every component.
    /// @param diagnostics Receives what the filter finds in the tables, or null to write nothing; it outlives the filter.
    ComponentFilter(std::unique_ptr<ServiceFilter> inner, ComponentPicks picks, std::shared_ptr<Diagnostics> diagnostics = nullptr);

    /// @brief Reads packets of the multiplex and appends those of the service that the picks keep.
    /// @details Packets of a service the inner filter drops never reach the picks.
    /// @param packets Whole packets of 188 bytes.
    /// @param kept Where the packets are appended.
    void filter(std::span<const std::uint8_t> packets, std::vector<std::uint8_t>& kept) override;

    /// @brief Lists the components the stream delivers now.
    /// @return The components the picks keep, in the order of the source map, or none until the map has been read; this function may be
    /// called from any thread.
    [[nodiscard]] std::vector<ListedComponent> listed() const;

private:
    /// @brief One transport packet.
    using Packet = PsiSectionReader::Packet;

    /// @brief Decides what becomes of one packet when the picks keep some components only.
    /// @param packet The packet.
    /// @param kept Where the packet is appended when it passes.
    void take(Packet packet, std::vector<std::uint8_t>& kept);
    /// @brief Reads the tables in packets that all pass, to list the components.
    /// @param packets Whole packets.
    void watch(std::span<const std::uint8_t> packets);
    /// @brief Follows the table of programmes to the identifier of the programme map.
    /// @param packet A packet of the table.
    void read_programmes(Packet packet);
    /// @brief Takes a programme map into the choice of the components that pass.
    /// @param section The section of the map.
    /// @param kept Where the rewritten map is appended, or null to write none.
    void apply(std::span<const std::uint8_t> section, std::vector<std::uint8_t>* kept);
    /// @brief Drops what was learned from the programme map, when the map moves.
    void forget_map();

    std::unique_ptr<ServiceFilter> inner_;
    ComponentPicks picks_;
    std::shared_ptr<Diagnostics> diagnostics_;
    PsiSectionReader programmes_;
    PsiSectionReader maps_;
    ProgrammeMapReader map_reader_;
    ProgrammeMapWriter map_writer_;
    ClockPacketWriter clock_writer_;
    std::vector<std::uint8_t> staged_;
    ProgrammeMap map_;
    std::vector<ComponentEntry> selected_;
    std::bitset<domain::PacketId::limit> passing_;
    std::optional<std::uint16_t> map_pid_;
    std::optional<std::uint16_t> clock_pid_;
    bool map_known_ = false;
    bool clock_only_ = false;
    mutable std::mutex mutex_;
    std::vector<ListedComponent> listed_;
};

} // namespace qvn::application