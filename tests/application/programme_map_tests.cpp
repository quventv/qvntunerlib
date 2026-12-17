#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string_view>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "../support/recording_diagnostics.hpp"
#include "application/programme_map.hpp"
#include "application/psi_section_reader.hpp"
#include "synthetic_service.hpp"

using namespace qvn::application;
using qvn::testing::RecordingDiagnostics;
namespace synthetic = qvn::testing::synthetic;
namespace domain = qvn::domain;

namespace {

/// @brief A sequence of bytes.
using Bytes = std::vector<std::uint8_t>;

/// @brief Closes a programme map of program 7 and clock 0x123 around its program descriptors and entries.
/// @param descriptors The program descriptors.
/// @param entries The entries.
/// @return The section, after its pointer field.
Bytes map_section(const Bytes& descriptors, const Bytes& entries)
{
    Bytes section{0x02, 0, 0, 0x00, 0x07, 0xC1, 0, 0, 0xE1, 0x23, 0xF0, static_cast<std::uint8_t>(descriptors.size())};
    section.insert(section.end(), descriptors.begin(), descriptors.end());
    section.insert(section.end(), entries.begin(), entries.end());
    const auto payload = synthetic::section_with_crc(std::move(section));
    return Bytes(payload.begin() + 1, payload.end());
}

/// @brief One entry of a map: its type, identifier and descriptors.
/// @param type The stream type.
/// @param pid The packet identifier.
/// @param descriptors The descriptors.
/// @return The entry.
Bytes entry(std::uint8_t type, std::uint16_t pid, const Bytes& descriptors)
{
    Bytes made{type, static_cast<std::uint8_t>(0xE0 | (pid >> 8)), static_cast<std::uint8_t>(pid), 0xF0, static_cast<std::uint8_t>(descriptors.size())};
    made.insert(made.end(), descriptors.begin(), descriptors.end());
    return made;
}

/// @brief Joins parts into one.
/// @param parts The parts.
/// @return The bytes.
Bytes joined(const std::vector<Bytes>& parts)
{
    Bytes made;
    for (const auto& part : parts) { made.insert(made.end(), part.begin(), part.end()); }
    return made;
}

/// @brief A map of one video, one audio, one teletext and one subtitle stream, in capital letters.
/// @return The entries.
Bytes four_streams()
{
    return joined({entry(0x02, 0x100, {}), entry(0x04, 0x101, {0x0A, 4, 'I', 'T', 'A', 0}), entry(0x06, 0x102, {0x56, 5, 'D', 'E', 'U', 0x08, 0x00}),
        entry(0x06, 0x103, {0x59, 8, 'f', 'r', 'a', 0x10, 0, 1, 0, 1})});
}

/// @brief Reads the language of a component.
/// @param each The component.
/// @return The language code, or empty.
std::string_view language_of(const ComponentEntry& each) { return std::string_view(each.language.data(), each.language_size); }

/// @brief Reads a written stream back through the section reader, as a receiver does.
/// @param stream The packets.
/// @param diagnostics Takes the lines of the readers.
/// @return The identifiers of the components found.
std::vector<std::uint16_t> identifiers_read_back(const Bytes& stream, const std::shared_ptr<RecordingDiagnostics>& diagnostics)
{
    PsiSectionReader sections(0x02, "programme map", diagnostics);
    const ProgrammeMapReader reader(diagnostics);
    std::vector<std::uint16_t> found;
    for (std::size_t at = 0; at + domain::transport_packet_size <= stream.size(); at += domain::transport_packet_size) {
        const auto count = sections.feed(PsiSectionReader::Packet(stream.data() + at, domain::transport_packet_size));
        for (std::size_t index = 0; index < count; ++index) {
            ProgrammeMap map;
            if (reader.read(sections.section(index), map)) {
                for (const auto& each : map.components) { found.push_back(each.pid); }
            }
        }
    }
    return found;
}

/// @brief A packet of identifier 0x0123 whose adaptation field has a length and flags, with six bytes of clock.
/// @param control The adaptation field control and the counter.
/// @param length The length of the adaptation field.
/// @param flags The flags of the adaptation field.
/// @return The packet.
std::array<std::uint8_t, domain::transport_packet_size> clock_packet(std::uint8_t control, std::uint8_t length, std::uint8_t flags)
{
    std::array<std::uint8_t, domain::transport_packet_size> packet{};
    packet.fill(0x5A);
    packet[0] = 0x47;
    packet[1] = 0xE1;
    packet[2] = 0x23;
    packet[3] = control;
    packet[4] = length;
    packet[5] = flags;
    for (std::size_t at = 6; at < 12; ++at) { packet[at] = static_cast<std::uint8_t>(at); }
    return packet;
}

} // namespace

TEST_CASE("A programme map gives its program, clock and every stream with its class and language in small letters", "[application][psi][map]")
{
    const auto diagnostics = std::make_shared<RecordingDiagnostics>();
    const auto section = map_section({0x09, 2, 0xAA, 0xBB}, four_streams());
    ProgrammeMap map;

    REQUIRE(ProgrammeMapReader(diagnostics).read(section, map));

    CHECK(map.program == 7);
    CHECK(map.clock == 0x123);
    CHECK(Bytes(map.program_descriptors.begin(), map.program_descriptors.end()) == Bytes{0x09, 2, 0xAA, 0xBB});
    REQUIRE(map.components.size() == 4);
    CHECK(map.components[0].kind == ComponentClass::video);
    CHECK(language_of(map.components[0]).empty());
    CHECK(map.components[1].kind == ComponentClass::audio);
    CHECK(language_of(map.components[1]) == "ita");
    CHECK(map.components[2].kind == ComponentClass::teletext);
    CHECK(language_of(map.components[2]) == "deu");
    CHECK(map.components[3].kind == ComponentClass::subtitle);
    CHECK(language_of(map.components[3]) == "fra");
    CHECK(map.components[3].pid == 0x103);
}

TEST_CASE("A map that is another table, a later section or too short is refused and leaves no stream behind", "[application][psi][map]")
{
    const auto diagnostics = std::make_shared<RecordingDiagnostics>();
    const ProgrammeMapReader reader(diagnostics);
    ProgrammeMap map;
    REQUIRE(reader.read(map_section({}, four_streams()), map));
    auto other = map_section({}, four_streams());
    other[0] = 0x00;
    auto later = map_section({}, four_streams());
    later[6] = 1;
    auto last = map_section({}, four_streams());
    last[7] = 1;
    const auto whole = map_section({}, {});

    CHECK_FALSE(reader.read(other, map));
    CHECK(map.components.empty());
    CHECK_FALSE(reader.read(later, map));
    CHECK_FALSE(reader.read(last, map));
    CHECK_FALSE(reader.read(std::span(whole).first(whole.size() - 1), map));
    CHECK(reader.read(whole, map));
}

TEST_CASE("Program descriptors or a last stream that overrun a map are said and never read past it", "[application][psi][map]")
{
    const auto diagnostics = std::make_shared<RecordingDiagnostics>();
    const ProgrammeMapReader reader(diagnostics);
    ProgrammeMap map;
    auto overrun = map_section({}, four_streams());
    overrun[11] = 200;
    auto cut = map_section({}, joined({entry(0x02, 0x100, {}), entry(0x04, 0x101, {0x0A, 4, 'i', 't', 'a', 0})}));
    cut[cut.size() - 4 - 6 - 1] = 7;

    CHECK_FALSE(reader.read(overrun, map));
    CHECK(diagnostics->count(DiagnosticLevel::warning, "map.program_info") == 1);
    REQUIRE(reader.read(cut, map));
    REQUIRE(map.components.size() == 1);
    CHECK(map.components[0].pid == 0x100);
    CHECK(diagnostics->count(DiagnosticLevel::warning, "map.entry") == 1);
}

TEST_CASE("A writer composes a new version only for a change, and the version wraps after thirty two", "[application][psi][map]")
{
    const auto diagnostics = std::make_shared<RecordingDiagnostics>();
    ProgrammeMapWriter writer(diagnostics);
    ProgrammeMap map;
    map.clock = 0x123;
    const auto version_after = [&](std::uint16_t pid) {
        const std::array selected{ComponentEntry{.pid = pid, .stream_type = 0x02, .descriptors = {}}};
        CHECK(writer.compose(map, selected));
        CHECK_FALSE(writer.compose(map, selected));
        Bytes stream;
        writer.write(synthetic::map_pid, 7, stream);
        const auto read = synthetic::map_of(stream);
        CHECK(read.crc_ok);
        CHECK(read.clock == 0x123);
        CHECK(read.pids == std::vector<std::uint16_t>{pid});
        return read.version;
    };

    for (std::uint16_t change = 0; change < 32; ++change) {
        CHECK(version_after(static_cast<std::uint16_t>(0x100 + change)) == change);
    }
    CHECK(version_after(0x100) == 0);
}

TEST_CASE("A map longer than a packet is written over several and read back whole", "[application][psi][map]")
{
    const auto diagnostics = std::make_shared<RecordingDiagnostics>();
    ProgrammeMapWriter writer(diagnostics);
    const Bytes descriptors(20, 0x00);
    std::vector<ComponentEntry> selected;
    std::vector<std::uint16_t> pids;
    for (std::uint16_t pid = 0x200; pid < 0x220; ++pid) {
        selected.push_back(ComponentEntry{.pid = pid, .stream_type = 0x02, .descriptors = descriptors});
        pids.push_back(pid);
    }
    REQUIRE(writer.compose(ProgrammeMap{}, selected));
    Bytes stream;

    writer.write(synthetic::map_pid, 7, stream);
    writer.write(synthetic::map_pid, 7, stream);

    REQUIRE(stream.size() % domain::transport_packet_size == 0);
    const auto packets = stream.size() / domain::transport_packet_size;
    REQUIRE(packets >= 10);
    for (std::size_t at = 0; at < packets; ++at) {
        CAPTURE(at);
        const auto* packet = stream.data() + at * domain::transport_packet_size;
        CHECK(packet[0] == 0x47);
        CHECK(((packet[1] & 0x40) != 0) == (at % (packets / 2) == 0));
        CHECK((packet[3] & 0x0F) == static_cast<int>(at & 0x0F));
    }
    auto twice = pids;
    twice.insert(twice.end(), pids.begin(), pids.end());
    CHECK(identifiers_read_back(stream, diagnostics) == twice);
}

TEST_CASE("A packet of the clock becomes its clock alone, and one with no clock writes nothing", "[application][psi][clock]")
{
    const ClockPacketWriter writer;
    Bytes out{0xEE};

    writer.write(clock_packet(0x37, 7, 0xD0), out);

    REQUIRE(out.size() == 1 + domain::transport_packet_size);
    const auto* clock = out.data() + 1;
    CHECK(clock[0] == 0x47);
    CHECK(clock[1] == 0x01);
    CHECK(clock[2] == 0x23);
    CHECK(clock[3] == 0x20);
    CHECK(clock[4] == 183);
    CHECK(clock[5] == 0x90);
    for (std::size_t at = 6; at < 12; ++at) { CHECK(clock[at] == static_cast<std::uint8_t>(at)); }
    for (std::size_t at = 12; at < domain::transport_packet_size; ++at) { CHECK(clock[at] == 0xFF); }

    out.clear();
    writer.write(clock_packet(0x17, 7, 0x10), out);
    writer.write(clock_packet(0x37, 6, 0x10), out);
    writer.write(clock_packet(0x37, 7, 0x80), out);
    auto unsynchronised = clock_packet(0x37, 7, 0x10);
    unsynchronised[0] = 0x46;
    writer.write(unsynchronised, out);
    CHECK(out.empty());
}
