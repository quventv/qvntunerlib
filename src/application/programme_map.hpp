#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string_view>
#include <vector>

#include "application/component_pick.hpp"
#include "application/diagnostics.hpp"
#include "domain/transport_packet.hpp"

namespace qvn::application {

/// @brief One component of a programme map, read in place: the descriptors point into the section it was read from.
struct ComponentEntry {
    /// @brief The packet identifier.
    std::uint16_t pid = 0;
    /// @brief The stream type.
    std::uint8_t stream_type = 0;
    /// @brief The class.
    ComponentClass kind = ComponentClass::data;
    /// @brief The language as three lowercase letters; meaningful when `language_size` is three.
    std::array<char, 3> language{};
    /// @brief Three when the descriptors declare a language, zero otherwise.
    std::uint8_t language_size = 0;
    /// @brief The descriptors of the entry; they live as long as the section.
    std::span<const std::uint8_t> descriptors;

    /// @brief Gets what a pick looks at.
    /// @return The facts, which borrow this entry.
    [[nodiscard]] ComponentFacts facts() const noexcept { return ComponentFacts{kind, std::string_view(language.data(), language_size), pid}; }

    /// @brief Makes the value a caller keeps.
    /// @return The component, with its own copies of the language and the descriptors.
    [[nodiscard]] ListedComponent listed() const;
};

/// @brief What a programme map says: the clock, the descriptors of the programme and its components, in the order of the map.
struct ProgrammeMap {
    /// @brief The number of the programme.
    std::uint16_t program = 0;
    /// @brief The packet identifier of the clock.
    std::uint16_t clock = 0;
    /// @brief The descriptors of the programme; they live as long as the section.
    std::span<const std::uint8_t> program_descriptors;
    /// @brief The components.
    std::vector<ComponentEntry> components;
};

/// @brief Reads a programme map out of a whole section.
class ProgrammeMapReader final {
public:
    /// @brief Makes the reader.
    /// @param diagnostics Takes the lines; not null.
    explicit ProgrammeMapReader(std::shared_ptr<Diagnostics> diagnostics);

    /// @brief Reads a section.
    /// @param section A whole section the section reader handed over, its checksum already verified.
    /// @param into Receives the map; what it held is replaced, and its storage is reused.
    /// @return True when the section is the one section of a programme map; false for any other, or for one whose lengths contradict one
    /// another, which is written at warning level.
    [[nodiscard]] bool read(std::span<const std::uint8_t> section, ProgrammeMap& into) const;

private:
    /// @brief Takes the lines of the reader.
    std::shared_ptr<Diagnostics> diagnostics_;
};

/// @brief Writes the programme map of the components a viewer keeps, as transport packets.
/// @details The version of the section moves when what the map names moves and stays when only the version of the source moves. The
/// buffers are kept between calls, so a map that repeats every few hundred milliseconds makes no allocation after the first.
class ProgrammeMapWriter final {
public:
    /// @brief Makes the writer.
    /// @param diagnostics Takes the lines; not null.
    explicit ProgrammeMapWriter(std::shared_ptr<Diagnostics> diagnostics);

    /// @brief Composes the body of the map that names some components.
    /// @param map The source map, whose clock and programme descriptors are kept.
    /// @param selected The components to name, in order.
    /// @return True when the body differs from the one composed before, which moves the version.
    [[nodiscard]] bool compose(const ProgrammeMap& map, std::span<const ComponentEntry> selected);

    /// @brief Appends the composed map as packets.
    /// @param pid The packet identifier of the map.
    /// @param program The number of the programme.
    /// @param out Receives whole packets.
    void write(std::uint16_t pid, std::uint16_t program, std::vector<std::uint8_t>& out);

private:
    /// @brief Takes the lines of the writer.
    std::shared_ptr<Diagnostics> diagnostics_;
    /// @brief The body being composed.
    std::vector<std::uint8_t> body_;
    /// @brief The body of the map last composed that differs from the one before.
    std::vector<std::uint8_t> last_body_;
    /// @brief The section being written, which is kept to reuse its storage.
    std::vector<std::uint8_t> payload_;
    /// @brief The version of the section.
    std::uint8_t version_ = 0;
    /// @brief The continuity counter of the packets written.
    std::uint8_t counter_ = 0;
};

/// @brief Reduces a packet of the clock to the adaptation field that carries it.
/// @details A packet with no payload keeps the counter of the packet before it, and the source packets of the dropped payload leave no
/// such value, so the counter is written as zero and stays there. The discontinuity indicator the source set is kept, so a jump of the
/// clock stays announced.
class ClockPacketWriter final {
public:
    /// @brief One whole packet.
    using Packet = std::span<const std::uint8_t, domain::transport_packet_size>;

    /// @brief Appends the clock of a packet.
    /// @param packet A packet of the identifier of the clock.
    /// @param out Receives a whole packet, or nothing when the packet carries no clock.
    void write(Packet packet, std::vector<std::uint8_t>& out) const;
};

} // namespace qvn::application