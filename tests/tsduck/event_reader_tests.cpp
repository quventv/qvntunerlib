#include <chrono>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../support/recording_diagnostics.hpp"
#include "../support/recording_telemetry.hpp"
#include "../support/section_crc.hpp"
#include "adapters/tsduck/tsduck_event_reader.hpp"
#include "application/network_clock.hpp"
#include "tsDuckContext.h"
#include "tsOneShotPacketizer.h"
#include "tsSection.h"
#include "tsTSPacket.h"

// TSDuck's headers undefine CHECK: Catch comes after them.
#include <catch2/catch_test_macros.hpp>

using namespace std::chrono_literals;
using qvn::adapters::TsduckEventReader;
using qvn::application::GuideEvent;
using qvn::application::GuideStore;

namespace {

/// @brief The bytes of a descriptor or a section.
using Bytes = std::vector<std::uint8_t>;

/// @brief The packet identifier of the event tables.
constexpr ts::PID event_pid = 0x12;
/// @brief The day the cases are placed on.
const std::chrono::sys_days day = std::chrono::year(2026) / 12 / 7;
/// @brief The instant the clock of the cases reads.
const std::chrono::sys_seconds noon = day + 12h;

/// @brief Spells a text as bytes.
/// @param written The text.
/// @return The bytes.
Bytes text(std::string_view written)
{
    return Bytes(written.begin(), written.end());
}

/// @brief Makes a short event descriptor in Italian.
/// @param title The bytes of the title.
/// @param description The bytes of the description.
/// @return The descriptor.
Bytes short_event(const Bytes& title, const Bytes& description = {})
{
    Bytes descriptor{0x4D, static_cast<std::uint8_t>(5 + title.size() + description.size()), 'i', 't', 'a',
        static_cast<std::uint8_t>(title.size())};
    descriptor.insert(descriptor.end(), title.begin(), title.end());
    descriptor.push_back(static_cast<std::uint8_t>(description.size()));
    descriptor.insert(descriptor.end(), description.begin(), description.end());
    return descriptor;
}

/// @brief Builds an event with packed start time and duration.
/// @param id The event identifier.
/// @param start The packed start time.
/// @param length The packed duration.
/// @param descriptors The descriptor bytes.
/// @param claimed_descriptors The declared descriptor length.
/// @param event_day The event's UTC day.
/// @return The encoded event.
Bytes event(std::uint16_t id, std::initializer_list<std::uint8_t> start, std::initializer_list<std::uint8_t> length, const Bytes& descriptors,
    std::size_t claimed_descriptors = SIZE_MAX, std::chrono::sys_days event_day = day)
{
    const auto julian = static_cast<std::uint16_t>(event_day.time_since_epoch().count() + 40587);
    const std::size_t loop = claimed_descriptors == SIZE_MAX ? descriptors.size() : claimed_descriptors;
    Bytes written{static_cast<std::uint8_t>(id >> 8), static_cast<std::uint8_t>(id), static_cast<std::uint8_t>(julian >> 8),
        static_cast<std::uint8_t>(julian)};
    written.insert(written.end(), start);
    written.insert(written.end(), length);
    written.push_back(static_cast<std::uint8_t>(0x80 | (loop >> 8)));
    written.push_back(static_cast<std::uint8_t>(loop));
    written.insert(written.end(), descriptors.begin(), descriptors.end());
    return written;
}

/// @brief Packetizes sections with independent PID counters.
class Air final {
public:
    /// @brief Packetizes a section of events and appends its packets.
    /// @param table The table identifier.
    /// @param service The service.
    /// @param events The events.
    /// @param pid The packet identifier.
    /// @param version The version of the section.
    void section(std::uint8_t table, std::uint16_t service, std::initializer_list<Bytes> events, ts::PID pid = event_pid,
        std::uint8_t version = 1)
    {
        Bytes payload{0x00, 0xCB, 0x21, 0x7C, 0x00, table};
        for (const Bytes& each : events) {
            payload.insert(payload.end(), each.begin(), each.end());
        }
        const auto built = std::make_shared<ts::Section>(table, true, service, version, true, std::uint8_t(0), std::uint8_t(0),
            payload.data(), payload.size(), pid);
        ts::OneShotPacketizer packetizer(duck_, pid);
        packetizer.addSection(built);
        ts::TSPacketVector packets;
        packetizer.getPackets(packets);
        for (ts::TSPacket packet : packets) {
            packet.setCC(continuity_[pid]++ & 0x0F);
            bytes.insert(bytes.end(), packet.b, packet.b + ts::PKT_SIZE);
        }
    }

    /// @brief The packets, in order.
    Bytes bytes;

private:
    /// @brief The context of the packetizer.
    ts::DuckContext duck_;
    /// @brief The continuity counter of each packet identifier.
    std::map<ts::PID, std::uint8_t> continuity_;
};

/// @brief Keeps the instants it is given.
class SeenTimes final : public qvn::application::TimeObserver {
public:
    /// @inheritdoc
    void observe(std::chrono::sys_seconds network) noexcept override { seen.push_back(network); }

    /// @brief The instants, in order.
    std::vector<std::chrono::sys_seconds> seen;
};

/// @brief Tells the instant it is built with.
class FixedClock final : public qvn::application::WallClock {
public:
    /// @brief Takes the instant.
    /// @param at The instant.
    explicit FixedClock(std::chrono::sys_seconds at) noexcept : at_(at) {}
    /// @inheritdoc
    [[nodiscard]] std::chrono::sys_seconds now() const override { return at_; }

private:
    /// @brief The instant.
    std::chrono::sys_seconds at_;
};

/// @brief Holds the store, the board, the observer and the clock a reader feeds and reads.
struct Rig {
    /// @brief Makes the store and the clock.
    /// @param capacity The capacity of the store.
    explicit Rig(std::size_t capacity = 64) : store(capacity, telemetry), clock(noon) {}

    /// @brief Gets the parts over the members.
    /// @return The parts, valid as long as this object.
    [[nodiscard]] qvn::application::ReceptionParts parts() { return {.events = store, .signal = board, .time = time, .clock = clock, .diagnostics = diagnostics}; }

    /// @brief Takes the telemetry of the store.
    qvn::testing::RecordingTelemetry telemetry;
    /// @brief The store.
    GuideStore store;
    /// @brief The signal board.
    qvn::application::SignalBoard board{1};
    /// @brief The observer of the time tables.
    SeenTimes time;
    /// @brief The clock.
    FixedClock clock;
    /// @brief The diagnostics.
    qvn::testing::RecordingDiagnostics diagnostics;
};

/// @brief Reads packets into a store.
/// @param packets The packets.
/// @param capacity The capacity of the store.
/// @return The events kept.
std::vector<GuideEvent> read(const Bytes& packets, std::size_t capacity = 64)
{
    Rig rig(capacity);
    TsduckEventReader reader(rig.parts());
    reader.read(packets);
    return rig.store.events();
}

/// @brief Builds the packet of a short section that a time table sends.
/// @param table The table identifier.
/// @param payload The bytes after the three of the section header, before a loop and a checksum.
/// @param with_crc Whether the table is a time offset table, which ends in an empty descriptor loop and a checksum.
/// @return The packet.
Bytes time_packet(std::uint8_t table, std::initializer_list<std::uint8_t> payload, bool with_crc)
{
    Bytes section{table, 0x70, 0};
    section.insert(section.end(), payload);
    if (with_crc) { section.insert(section.end(), {0xF0, 0x00}); }
    section[2] = static_cast<std::uint8_t>(section.size() - 3 + (with_crc ? 4 : 0));
    if (with_crc) {
        const auto crc = qvn::testing::SectionCrc().of(section);
        for (unsigned at = 0; at < 4; ++at) { section.push_back(static_cast<std::uint8_t>(crc >> (24 - at * 8))); }
    }
    Bytes packet{0x47, 0x40, 0x14, 0x10, 0x00};
    packet.insert(packet.end(), section.begin(), section.end());
    packet.resize(ts::PKT_SIZE, 0xFF);
    return packet;
}

} // namespace

TEST_CASE("An event is read with its service, its stream, its network, its start and its length", "[tsduck][guide]")
{
    Air air;
    air.section(0x4E, 1551, {event(0x1234, {0x20, 0x30, 0x00}, {0x01, 0x45, 0x30}, short_event(text("Telegiornale"), text("Le notizie")))});

    const auto events = read(air.bytes);

    REQUIRE(events.size() == 1);
    CHECK(events[0].original_network == 0x217C);
    CHECK(events[0].transport_stream == 0x00CB);
    CHECK(events[0].service.value() == 1551);
    CHECK(events[0].event == 0x1234);
    CHECK(events[0].starts == day + 20h + 30min);
    CHECK(events[0].lasts == 1h + 45min + 30s);
    CHECK(events[0].title == "Telegiornale");
    CHECK(events[0].description == "Le notizie");
}

TEST_CASE("Italian accents written the broadcast way arrive as UTF-8", "[tsduck][guide]")
{
    Air air;
    const Bytes title{'C', 'i', 't', 't', 0xC1, 'a', ' ', 0xC1, 'e', ' ', 'p', 'i', 0xC1, 'u'};
    Bytes marked{0x15};
    for (const char each : std::string_view("Perch\xC3\xA9 s\xC3\xAC")) {
        marked.push_back(static_cast<std::uint8_t>(each));
    }
    air.section(0x4E, 1, {event(1, {0x13, 0x00, 0x00}, {0x01, 0x00, 0x00}, short_event(title, marked))});

    const auto events = read(air.bytes);

    REQUIRE(events.size() == 1);
    CHECK(events[0].title == "Citt\xC3\xA0 \xC3\xA8 pi\xC3\xB9");
    CHECK(events[0].description == "Perch\xC3\xA9 s\xC3\xAC");
}

TEST_CASE("Text that is not what its marker says keeps its event and the one after it", "[tsduck][guide]")
{
    Air air;
    air.section(0x4E, 1,
        {event(1, {0x13, 0x00, 0x00}, {0x01, 0x00, 0x00}, short_event(Bytes{0x15, 'a', 0xC3, 0x28, 0xFF, 'b', 0xE2, 0x82})),
            event(2, {0x14, 0x00, 0x00}, {0x01, 0x00, 0x00}, short_event(text("Dopo")))});

    const auto events = read(air.bytes);

    REQUIRE(events.size() == 2);
    CHECK(events[0].title.find('a') != std::string::npos);
    CHECK(events[1].title == "Dopo");
}

TEST_CASE("Emphasis marks leave a title and a broadcast line break becomes a space", "[tsduck][guide]")
{
    Air air;
    air.section(0x4E, 1, {event(1, {0x13, 0x00, 0x00}, {0x01, 0x00, 0x00}, short_event(Bytes{0x86, 'F', 'i', 'l', 'm', 0x87, 0x8A, 'o', 'r', 'a'}))});

    const auto events = read(air.bytes);

    REQUIRE(events.size() == 1);
    CHECK(events[0].title == "Film ora");
}

TEST_CASE("A section whose checksum is wrong is passed over and the next whole one is read", "[tsduck][guide]")
{
    Air air;
    air.section(0x4E, 1, {event(1, {0x13, 0x00, 0x00}, {0x01, 0x00, 0x00}, short_event(text("Guasto")))});
    const std::size_t broken = air.bytes.size();
    air.bytes[40] ^= 0x01;
    air.section(0x4E, 2, {event(2, {0x13, 0x00, 0x00}, {0x01, 0x00, 0x00}, short_event(text("Intero")))});

    Rig rig(8);
    TsduckEventReader reader(rig.parts());
    reader.read(std::span(air.bytes).first(broken));
    CHECK(rig.store.size() == 0);
    reader.read(std::span(air.bytes).subspan(broken));

    const auto events = rig.store.events();
    REQUIRE(events.size() == 1);
    CHECK(events[0].title == "Intero");
}

TEST_CASE("An event whose start or length is not a time is passed over, the others of its section kept", "[tsduck][guide]")
{
    Air air;
    air.section(0x4E, 1,
        {event(1, {0x25, 0x00, 0x00}, {0x01, 0x00, 0x00}, short_event(text("Ora 25"))),
            event(2, {0x13, 0x6A, 0x00}, {0x01, 0x00, 0x00}, short_event(text("Minuto A"))),
            event(3, {0xFF, 0xFF, 0xFF}, {0x01, 0x00, 0x00}, short_event(text("Senza inizio"))),
            event(4, {0x13, 0x00, 0x00}, {0x01, 0x60, 0x00}, short_event(text("Durata 60"))),
            event(5, {0x13, 0x00, 0x60}, {0x01, 0x00, 0x00}, short_event(text("Secondo 60"))),
            event(6, {0x23, 0x59, 0x59}, {0x99, 0x59, 0x59}, short_event(text("Buono")))});

    const auto events = read(air.bytes);

    REQUIRE(events.size() == 1);
    CHECK(events[0].event == 6);
    CHECK(events[0].starts == day + 23h + 59min + 59s);
    CHECK(events[0].lasts == 99h + 59min + 59s);
}

TEST_CASE("Descriptors that claim more than their section holds end the section, earlier events kept", "[tsduck][guide]")
{
    Air air;
    air.section(0x4E, 1,
        {event(1, {0x13, 0x00, 0x00}, {0x01, 0x00, 0x00}, short_event(text("Primo"))),
            event(2, {0x14, 0x00, 0x00}, {0x01, 0x00, 0x00}, short_event(text("Tronco")), 4000)});

    const auto events = read(air.bytes);

    REQUIRE(events.size() == 1);
    CHECK(events[0].title == "Primo");
}

TEST_CASE("Each event claiming a descriptor loop past its section writes a debug line with the running count", "[tsduck][guide]")
{
    Air air;
    air.section(0x4E, 1, {event(2, {0x14, 0x00, 0x00}, {0x01, 0x00, 0x00}, short_event(text("Tronco")), 4000)});
    air.section(0x4E, 2, {event(3, {0x14, 0x00, 0x00}, {0x01, 0x00, 0x00}, short_event(text("Tronco")), 4000)});
    Rig rig;
    TsduckEventReader reader(rig.parts());

    reader.read(air.bytes);

    CHECK(rig.store.size() == 0);
    CHECK(rig.diagnostics.count(qvn::application::DiagnosticLevel::debug, "event.section") == 2);
    CHECK(rig.diagnostics.last_message("event.section").contains("2 such events"));
}

TEST_CASE("A descriptor longer than its loop, or a title longer than its descriptor, leaves the event untitled", "[tsduck][guide]")
{
    Air air;
    Bytes long_title = short_event(text("Titolo"));
    long_title[5] = 200;
    air.section(0x4E, 1,
        {event(1, {0x13, 0x00, 0x00}, {0x01, 0x00, 0x00}, Bytes{0x4D, 0x40, 'i', 't', 'a'}),
            event(2, {0x14, 0x00, 0x00}, {0x01, 0x00, 0x00}, long_title),
            event(3, {0x15, 0x00, 0x00}, {0x01, 0x00, 0x00}, Bytes{0x4D, 0x02, 'i', 't'}),
            event(4, {0x16, 0x00, 0x00}, {0x01, 0x00, 0x00}, Bytes{0x4D}),
            event(5, {0x17, 0x00, 0x00}, {0x01, 0x00, 0x00}, {})});

    const auto events = read(air.bytes);

    REQUIRE(events.size() == 5);
    for (const GuideEvent& each : events) {
        CHECK(each.title.empty());
        CHECK(each.description.empty());
    }
}

TEST_CASE("The first whole short event descriptor names the event, past descriptors of other kinds", "[tsduck][guide]")
{
    Air air;
    Bytes descriptors{0x54, 0x02, 0x10, 0x00};
    const Bytes first = short_event(text("Primo"));
    const Bytes second = short_event(text("Secondo"));
    descriptors.insert(descriptors.end(), first.begin(), first.end());
    descriptors.insert(descriptors.end(), second.begin(), second.end());
    air.section(0x4E, 1, {event(1, {0x13, 0x00, 0x00}, {0x01, 0x00, 0x00}, descriptors)});

    const auto events = read(air.bytes);

    REQUIRE(events.size() == 1);
    CHECK(events[0].title == "Primo");
}

TEST_CASE("Schedules and other streams are read; other tables and other PIDs are not", "[tsduck][guide]")
{
    Air air;
    air.section(0x4F, 1, {event(1, {0x13, 0x00, 0x00}, {0x01, 0x00, 0x00}, short_event(text("Altro flusso")))});
    air.section(0x50, 2, {event(2, {0x13, 0x00, 0x00}, {0x01, 0x00, 0x00}, short_event(text("Palinsesto")))});
    air.section(0x6F, 3, {event(3, {0x13, 0x00, 0x00}, {0x01, 0x00, 0x00}, short_event(text("Ultima tabella")))});
    air.section(0x42, 4, {event(4, {0x13, 0x00, 0x00}, {0x01, 0x00, 0x00}, short_event(text("Non una guida")))});
    air.section(0x70, 5, {event(5, {0x13, 0x00, 0x00}, {0x01, 0x00, 0x00}, short_event(text("Oltre")))});
    air.section(0x4E, 6, {event(6, {0x13, 0x00, 0x00}, {0x01, 0x00, 0x00}, short_event(text("Altro PID")))}, 0x13);

    const auto events = read(air.bytes);

    REQUIRE(events.size() == 3);
    CHECK(events[0].service.value() == 1);
    CHECK(events[1].service.value() == 2);
    CHECK(events[2].service.value() == 3);
}

TEST_CASE("An event announced again under a new version replaces the one kept", "[tsduck][guide]")
{
    Air air;
    air.section(0x4E, 1, {event(1, {0x13, 0x00, 0x00}, {0x01, 0x00, 0x00}, short_event(text("Prima")))});
    air.section(0x4E, 1, {event(1, {0x13, 0x30, 0x00}, {0x02, 0x00, 0x00}, short_event(text("Poi")))}, event_pid, 2);

    const auto events = read(air.bytes);

    REQUIRE(events.size() == 1);
    CHECK(events[0].title == "Poi");
    CHECK(events[0].starts == day + 13h + 30min);
}

TEST_CASE("Packets cut short, without sync or carrying nothing are read without an event", "[tsduck][guide]")
{
    Air air;
    air.section(0x4E, 1, {event(1, {0x13, 0x00, 0x00}, {0x01, 0x00, 0x00}, short_event(text("Intero")))});
    Bytes cut(air.bytes.begin(), air.bytes.begin() + 100);
    Bytes unsynced = air.bytes;
    unsynced[0] = 0x00;

    CHECK(read({}).empty());
    CHECK(read(cut).empty());
    CHECK(read(unsynced).empty());
    CHECK(read(Bytes(188 * 3, 0xFF)).empty());
    CHECK(read(air.bytes).size() == 1);
}

TEST_CASE("An event that has ended is not kept, and a full store loses none it holds", "[tsduck][guide]")
{
    Air air;
    air.section(0x4E, 1,
        {event(1, {0x10, 0x00, 0x00}, {0x01, 0x00, 0x00}, short_event(text("Finito"))),
            event(2, {0x11, 0x30, 0x00}, {0x01, 0x00, 0x00}, short_event(text("In onda"))),
            event(3, {0x13, 0x00, 0x00}, {0x01, 0x00, 0x00}, short_event(text("Prossimo")))});

    const auto events = read(air.bytes, 1);

    REQUIRE(events.size() == 1);
    CHECK(events[0].title == "In onda");
}

TEST_CASE("Broadcast events spanning DST transitions retain UTC times in the assembled guide", "[tsduck][guide][dst]")
{
    const std::chrono::sys_days spring = std::chrono::year(2026) / 3 / 29;
    const std::chrono::sys_days autumn = std::chrono::year(2026) / 10 / 25;
    Air air;
    air.section(0x4E, 1551, {event(1, {0x00, 0x30, 0x00}, {0x02, 0x00, 0x00}, short_event(text("Spring")), SIZE_MAX, spring)}, event_pid, 1);
    air.section(0x4E, 1551, {event(2, {0x00, 0x30, 0x00}, {0x02, 0x00, 0x00}, short_event(text("Autumn")), SIZE_MAX, autumn)}, event_pid, 2);
    std::vector<GuideEvent> decoded;
    TsduckEventReader reader([&](GuideEvent value) { decoded.push_back(std::move(value)); });
    reader.read(air.bytes);
    REQUIRE(decoded.size() == 2);
    const auto assembled = qvn::application::GuideAssembler().assemble(decoded);
    REQUIRE(assembled);
    CHECK(assembled->find("start=\"20260329003000 +0000\" stop=\"20260329023000 +0000\"") != std::string::npos);
    CHECK(assembled->find("start=\"20261025003000 +0000\" stop=\"20261025023000 +0000\"") != std::string::npos);
    CHECK(assembled->find("Spring") < assembled->find("Autumn"));
}

TEST_CASE("An event keeps its long text, genres, ratings and components beside its title", "[tsduck][guide][details]")
{
    Bytes descriptors = short_event(text("Titolo"), text("Breve"));
    const Bytes extended{0x4E, 0x0E, 0x00, 'i', 't', 'a', 0x00, 0x08, 'T', 'e', 's', 't', 'o', ' ', 'l', 'u'};
    const Bytes second{0x4E, 0x09, 0x10, 'i', 't', 'a', 0x00, 0x03, 'n', 'g', 'o'};
    const Bytes content{0x54, 0x04, 0x13, 0x00, 0x40, 0x01};
    const Bytes rating{0x55, 0x04, 'I', 'T', 'A', 0x07};
    const Bytes component{0x50, 0x06, 0x05, 0x0B, 0x01, 'i', 't', 'a'};
    for (const Bytes& each : {extended, second, content, rating, component}) { descriptors.insert(descriptors.end(), each.begin(), each.end()); }
    Air air;
    air.section(0x4E, 1551, {event(0x1234, {0x20, 0x30, 0x00}, {0x01, 0x00, 0x00}, descriptors)});

    const auto events = read(air.bytes);

    REQUIRE(events.size() == 1);
    CHECK(events[0].title == "Titolo");
    CHECK(events[0].description == "Breve");
    CHECK(events[0].details.extended_description == "Testo lungo");
    CHECK((events[0].details.content == std::vector<qvn::domain::ContentNibble>{{1, 3, 0}, {4, 0, 1}}));
    CHECK((events[0].details.ratings == std::vector<qvn::domain::ParentalRating>{{"ITA", 7}}));
    CHECK((events[0].details.components == std::vector<qvn::domain::EventComponent>{{5, 0x0B, 1, "ita"}}));
}

TEST_CASE("A content descriptor of several pairs gives each its own genre down to the guide", "[tsduck][guide][details][content]")
{
    Bytes descriptors = short_event(text("Titolo"), text("Breve"));
    const Bytes content{0x54, 0x06, 0x20, 0x00, 0x43, 0x00, 0x71, 0x12};
    descriptors.insert(descriptors.end(), content.begin(), content.end());
    Air air;
    air.section(0x4E, 1551, {event(0x1234, {0x20, 0x30, 0x00}, {0x01, 0x00, 0x00}, descriptors)});

    const auto events = read(air.bytes);

    REQUIRE(events.size() == 1);
    CHECK((events[0].details.content == std::vector<qvn::domain::ContentNibble>{{2, 0, 0}, {4, 3, 0}, {7, 1, 0x12}}));
    const auto assembled = qvn::application::GuideAssembler().assemble(events);
    REQUIRE(assembled);
    const auto news = assembled->find("<category>News/Current affairs</category>");
    const auto sports = assembled->find("<category>Sports</category>");
    const auto arts = assembled->find("<category>Arts/Culture</category>");
    CHECK(news != std::string::npos);
    CHECK(sports != std::string::npos);
    CHECK(arts != std::string::npos);
    CHECK(news < sports);
    CHECK(sports < arts);
    CHECK(assembled->find("Movie/Drama") == std::string::npos);
    CHECK(assembled->find("<category>Sports</category>", sports + 1) == std::string::npos);
}

TEST_CASE("Long text in the broadcast encoding arrives as UTF-8", "[tsduck][guide][details]")
{
    Bytes descriptors = short_event(text("T"));
    const Bytes extended{0x4E, 0x0D, 0x00, 'i', 't', 'a', 0x00, 0x07, 'C', 'i', 't', 't', 0xC1, 'a', '!'};
    descriptors.insert(descriptors.end(), extended.begin(), extended.end());
    Air air;
    air.section(0x4E, 1, {event(1, {0x13, 0x00, 0x00}, {0x01, 0x00, 0x00}, descriptors)});

    const auto events = read(air.bytes);

    REQUIRE(events.size() == 1);
    CHECK(events[0].details.extended_description == "Citt\xC3\xA0!");
}

TEST_CASE("A time and date table gives the instant the multiplex announces", "[tsduck][guide][time]")
{
    SeenTimes times;
    TsduckEventReader reader([](GuideEvent) {}, times);

    reader.read(time_packet(0x70, {0xEF, 0xC5, 0x12, 0x00, 0x00}, false));

    REQUIRE(times.seen.size() == 1);
    CHECK(times.seen[0] == noon);
}

TEST_CASE("A time offset table gives its instant too", "[tsduck][guide][time]")
{
    SeenTimes times;
    TsduckEventReader reader([](GuideEvent) {}, times);

    reader.read(time_packet(0x73, {0xEF, 0xC5, 0x12, 0x30, 0x45}, true));

    REQUIRE(times.seen.size() == 1);
    CHECK(times.seen[0] == noon + 30min + 45s);
}

TEST_CASE("A time table that is short, of another kind or with an impossible time is passed over", "[tsduck][guide][time]")
{
    SeenTimes times;
    TsduckEventReader reader([](GuideEvent) {}, times);

    reader.read(time_packet(0x70, {0xEF, 0xC5, 0x12}, false));
    reader.read(time_packet(0x71, {0xEF, 0xC5, 0x12, 0x00, 0x00}, false));
    reader.read(time_packet(0x70, {0xEF, 0xC5, 0x25, 0x00, 0x00}, false));

    CHECK(times.seen.empty());
}

TEST_CASE("A packet flagged as an error gives no instant and the next whole one does", "[tsduck][guide][time]")
{
    SeenTimes times;
    TsduckEventReader reader([](GuideEvent) {}, times);
    // A time and date table carries no checksum.
    Bytes flagged = time_packet(0x70, {0x91, 0xC5, 0x12, 0x00, 0x00}, false);
    flagged[1] |= 0x80;

    reader.read(flagged);
    CHECK(times.seen.empty());
    reader.read(time_packet(0x70, {0xEF, 0xC5, 0x12, 0x00, 0x00}, false));

    REQUIRE(times.seen.size() == 1);
    CHECK(times.seen[0] == noon);
}

TEST_CASE("A reader built without a time receiver leaves the time tables alone and still reads events", "[tsduck][guide][time]")
{
    Air air;
    air.section(0x4E, 1, {event(1, {0x13, 0x00, 0x00}, {0x01, 0x00, 0x00}, short_event(text("T")))});
    Bytes stream = time_packet(0x70, {0xEF, 0xC5, 0x12, 0x00, 0x00}, false);
    stream.insert(stream.end(), air.bytes.begin(), air.bytes.end());
    std::vector<GuideEvent> events;
    TsduckEventReader reader([&events](GuideEvent event) { events.push_back(std::move(event)); });

    reader.read(stream);

    CHECK(events.size() == 1);
}

TEST_CASE("A reader bound to parts hands the instant of a time table to their observer", "[tsduck][guide][time]")
{
    Rig rig;
    TsduckEventReader reader(rig.parts());

    reader.read(time_packet(0x70, {0xEF, 0xC5, 0x12, 0x00, 0x00}, false));

    REQUIRE(rig.time.seen.size() == 1);
    CHECK(rig.time.seen[0] == noon);
}

TEST_CASE("A time table read through the parts reaches the network clock, which finds the local clock wrong", "[tsduck][guide][time]")
{
    qvn::testing::RecordingDiagnostics diagnostics;
    const FixedClock local(noon + 5h);
    qvn::application::NetworkClock network(local, diagnostics);
    qvn::testing::RecordingTelemetry telemetry;
    GuideStore store(8, telemetry);
    qvn::application::SignalBoard board(1);
    TsduckEventReader reader({.events = store, .signal = board, .time = network, .clock = local, .diagnostics = diagnostics});

    reader.read(time_packet(0x70, {0xEF, 0xC5, 0x12, 0x00, 0x00}, false));

    const auto reading = network.read();
    REQUIRE(reading);
    CHECK(reading->skew == -5h);
    CHECK(reading->suspect());
    CHECK(diagnostics.count(qvn::application::DiagnosticLevel::warning, "clock.skew") == 1);
}
