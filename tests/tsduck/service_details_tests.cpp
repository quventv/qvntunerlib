#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "../support/recording_diagnostics.hpp"
#include "adapters/tsduck/service_details_reader.hpp"
#include "adapters/tsduck/ts_service_reader.hpp"
#include "table_fixtures.hpp"
#include "tsDuckContext.h"
#include "tsPAT.h"
#include "tsPMT.h"
#include "tsSDT.h"
#include "tsServiceDescriptor.h"
#include "tsTSPacket.h"

// TSDuck's headers undefine CHECK: Catch comes after them.
#include <catch2/catch_test_macros.hpp>

using namespace qvn;
using Bytes = std::vector<std::uint8_t>;

namespace {

/// @brief The transport stream of the recordings.
constexpr std::uint16_t transport = 203;
/// @brief The network of the recordings.
constexpr std::uint16_t network = 8572;

/// @brief A conditional access descriptor.
const Bytes access_descriptor{0x09, 0x04, 0x06, 0x04, 0xE1, 0x00};
/// @brief An audio descriptor that names Italian.
const Bytes italian_audio{0x0A, 0x04, 'i', 't', 'a', 0x00};
/// @brief A subtitling descriptor that names Italian.
const Bytes subtitling{0x59, 0x08, 'i', 't', 'a', 0x10, 0x00, 0x01, 0x00, 0x01};
/// @brief A teletext descriptor that names Italian.
const Bytes teletext{0x56, 0x05, 'i', 't', 'a', 0x09, 0x00};

/// @brief Describes a service by type, provider and name in a service table.
/// @param table The service table.
/// @param service The service.
/// @param type The service type.
/// @param provider The provider.
/// @param name The name.
/// @param scrambled Whether the table calls the service scrambled.
void describe(ts::SDT& table, std::uint16_t service, std::uint8_t type, const ts::UString& provider, const ts::UString& name, bool scrambled)
{
    ts::DuckContext duck;
    table.services[service].descs.add(duck, ts::ServiceDescriptor(type, provider, name));
    table.services[service].CA_controlled = scrambled;
}

/// @brief Adds a stream to a programme map.
/// @param map The programme map.
/// @param pid The packet identifier of the stream.
/// @param type The stream type.
/// @param descriptors The descriptors of the stream.
void add_stream(ts::PMT& map, ts::PID pid, std::uint8_t type, const std::vector<Bytes>& descriptors = {})
{
    auto& stream = map.streams[pid];
    stream.stream_type = type;
    for (const auto& each : descriptors) { stream.descs.add(each.data(), each.size()); }
}

/// @brief Names a component in one line.
class Text final : public domain::ServiceComponentVisitor<std::string> {
public:
    /// @inheritdoc
    std::string visit(const domain::VideoComponent& component) override { return "video " + std::to_string(component.pid()); }
    /// @inheritdoc
    std::string visit(const domain::AudioComponent& component) override { return "audio " + std::to_string(component.pid()) + " " + component.language().text(); }
    /// @inheritdoc
    std::string visit(const domain::SubtitleComponent& component) override { return "subtitle " + std::to_string(component.pid()); }
    /// @inheritdoc
    std::string visit(const domain::TeletextComponent& component) override { return "teletext " + std::to_string(component.pid()); }
    /// @inheritdoc
    std::string visit(const domain::DataComponent& component) override { return "data " + std::to_string(component.pid()); }
};

/// @brief Names the components of a service.
/// @param details The details of the service.
/// @return One line for each component.
std::vector<std::string> texts(const domain::ServiceDetails& details)
{
    std::vector<std::string> listed;
    Text visitor;
    for (const auto& component : details.components.value_or(std::vector<std::shared_ptr<const domain::ServiceComponent>>{})) { listed.push_back(component->accept(visitor)); }
    return listed;
}

/// @brief Builds a multiplex of five services: a high definition one, a scrambled radio, an unknown type, a typeless and a bare one.
/// @return The packets of the multiplex.
Bytes multiplex()
{
    ts::SDT services(true, 1, true, transport, network);
    describe(services, 1, 0x19, u"Rai", u"Uno HD", false);
    describe(services, 2, 0x02, u"Rai", u"Radio", true);
    describe(services, 3, 0x7E, u"Other", u"Odd", false);
    describe(services, 4, 0x00, u"", u"No type", false);
    services.services[5].CA_controlled = false;

    ts::PAT association(1, true, transport, ts::PID_NIT);
    association.pmts[1] = 0x100;
    association.pmts[2] = 0x110;
    association.pmts[3] = 0x120;

    ts::PMT television(1, true, 1, 0x101);
    add_stream(television, 0x101, 0x1B);
    add_stream(television, 0x102, 0x0F, {italian_audio});
    add_stream(television, 0x103, 0x06, {subtitling, teletext});
    ts::PMT radio(1, true, 2, 0x111);
    add_stream(radio, 0x111, 0x03);

    Bytes bytes;
    qvn::testing::append_tables(bytes, ts::PID_SDT, {&services});
    qvn::testing::append_tables(bytes, ts::PID_PAT, {&association});
    qvn::testing::append_tables(bytes, 0x100, {&television});
    qvn::testing::append_tables(bytes, 0x110, {&radio});
    return bytes;
}

/// @brief Reads the services of a recording.
/// @param bytes The packets.
/// @return The services.
std::vector<application::ScannedService> read(const Bytes& bytes)
{
    auto services = adapters::TsServiceReader().read(bytes);
    REQUIRE(services);
    return std::move(*services);
}

/// @brief Feeds the whole packets of a recording to the collection of programmes.
/// @param programmes The collection.
/// @param bytes The packets.
void feed_packets(adapters::ServiceProgrammes& programmes, std::span<const std::uint8_t> bytes)
{
    for (std::size_t at = 0; at + ts::PKT_SIZE <= bytes.size(); at += ts::PKT_SIZE) {
        ts::TSPacket packet;
        std::copy_n(bytes.begin() + static_cast<std::ptrdiff_t>(at), ts::PKT_SIZE, packet.b);
        programmes.feed(packet);
    }
}

} // namespace

TEST_CASE("A recording's services come with their kind, provider, picture size, scrambling and streams", "[tsduck][details]")
{
    const auto services = read(multiplex());

    REQUIRE(services.size() == 5);
    const auto& television = services[0].details;
    CHECK(television.service_type == 0x19);
    CHECK(television.kind == domain::ServiceKind::television);
    CHECK(television.provider == "Rai");
    CHECK(television.high_definition == true);
    CHECK(television.scrambled == false);
    CHECK(television.components.has_value());
    CHECK((texts(television) == std::vector<std::string>{"video 257", "audio 258 ita", "teletext 259", "subtitle 259"}));
    const auto& radio = services[1].details;
    CHECK(radio.kind == domain::ServiceKind::radio);
    CHECK(radio.scrambled == true);
    CHECK_FALSE(radio.high_definition.has_value());
    CHECK((texts(radio) == std::vector<std::string>{"audio 273 "}));
}

TEST_CASE("A service whose programme map never arrives keeps what its service table says", "[tsduck][details]")
{
    const auto services = read(multiplex());

    const auto& unknown = services[2].details;
    CHECK(unknown.service_type == 0x7E);
    CHECK(unknown.kind == domain::ServiceKind::unclassified);
    CHECK_FALSE(unknown.high_definition.has_value());
    CHECK_FALSE(unknown.components.has_value());
    CHECK(unknown.provider == "Other");
}

TEST_CASE("A service type of zero or a missing service descriptor announces no type", "[tsduck][details]")
{
    const auto services = read(multiplex());

    for (const auto index : {3u, 4u}) {
        CAPTURE(index);
        const auto& details = services[index].details;
        CHECK_FALSE(details.service_type.has_value());
        CHECK(details.kind == domain::ServiceKind::unclassified);
        CHECK(details.provider.empty());
        CHECK(details.scrambled == false);
    }
}

TEST_CASE("A conditional access descriptor in a programme map scrambles a service the service table calls free", "[tsduck][details]")
{
    ts::SDT services(true, 1, true, transport, network);
    describe(services, 1, 0x01, u"P", u"Free in the table", false);
    describe(services, 2, 0x01, u"P", u"Free in the table", false);
    ts::PAT association(1, true, transport, ts::PID_NIT);
    association.pmts[1] = 0x100;
    association.pmts[2] = 0x110;
    ts::PMT at_stream(1, true, 1, 0x101);
    add_stream(at_stream, 0x101, 0x1B, {access_descriptor});
    ts::PMT at_programme(1, true, 2, 0x111);
    add_stream(at_programme, 0x111, 0x1B);
    at_programme.descs.add(access_descriptor.data(), access_descriptor.size());
    Bytes bytes;
    qvn::testing::append_tables(bytes, ts::PID_SDT, {&services});
    qvn::testing::append_tables(bytes, ts::PID_PAT, {&association});
    qvn::testing::append_tables(bytes, 0x100, {&at_stream});
    qvn::testing::append_tables(bytes, 0x110, {&at_programme});

    const auto listed = read(bytes);

    REQUIRE(listed.size() == 2);
    CHECK(listed[0].details.scrambled == true);
    CHECK(listed[1].details.scrambled == true);
}

TEST_CASE("Every announced service type names a kind and only the high definition ones say so", "[tsduck][details]")
{
    /// @brief What a service type is expected to give.
    struct Row {
        /// @brief The service type.
        std::uint8_t type;
        /// @brief The kind the type names.
        domain::ServiceKind kind;
        /// @brief Whether the type says high definition, when it says.
        std::optional<bool> high_definition;
    };
    using domain::ServiceKind;
    const std::vector<Row> rows{{0x01, ServiceKind::television, std::nullopt}, {0x02, ServiceKind::radio, std::nullopt},
        {0x03, ServiceKind::data, std::nullopt}, {0x0A, ServiceKind::radio, std::nullopt}, {0x0C, ServiceKind::data, std::nullopt},
        {0x11, ServiceKind::television, true}, {0x16, ServiceKind::television, false}, {0x19, ServiceKind::television, true},
        {0x1C, ServiceKind::television, true}, {0x1F, ServiceKind::television, std::nullopt}, {0x7E, ServiceKind::unclassified, std::nullopt},
        {0xFF, ServiceKind::unclassified, std::nullopt}};
    ts::SDT services(true, 1, true, transport, network);
    for (const auto& row : rows) { describe(services, row.type, row.type, u"P", u"N", false); }
    Bytes bytes;
    qvn::testing::append_tables(bytes, ts::PID_SDT, {&services});

    const auto listed = read(bytes);

    REQUIRE(listed.size() == rows.size());
    for (std::size_t at = 0; at < rows.size(); ++at) {
        CAPTURE(static_cast<int>(rows[at].type));
        CHECK(listed[at].details.kind == rows[at].kind);
        CHECK(listed[at].details.high_definition == rows[at].high_definition);
    }
}

TEST_CASE("A programme map for a service the service table omits still describes it", "[tsduck][details]")
{
    ts::SDT services(true, 1, true, transport, network);
    describe(services, 1, 0x01, u"P", u"N", false);
    ts::PAT association(1, true, transport, ts::PID_NIT);
    association.pmts[1] = 0x100;
    association.pmts[6] = 0x130;
    ts::PMT known(1, true, 1, 0x101);
    add_stream(known, 0x101, 0x1B);
    ts::PMT extra(1, true, 6, 0x131);
    add_stream(extra, 0x131, 0x03, {access_descriptor});
    ts::DuckContext duck;
    Bytes bytes;
    qvn::testing::append_tables(bytes, ts::PID_PAT, {&association});
    qvn::testing::append_tables(bytes, 0x100, {&known});
    qvn::testing::append_tables(bytes, 0x130, {&extra});
    adapters::ServiceProgrammes programmes(duck);
    feed_packets(programmes, bytes);

    const auto described = adapters::ServiceDetailsReader().read(duck, &services, &programmes);

    REQUIRE(described.size() == 2);
    CHECK(described.at(6).components.has_value());
    CHECK(described.at(6).scrambled == true);
    CHECK_FALSE(described.at(6).service_type.has_value());
    CHECK((texts(described.at(6)) == std::vector<std::string>{"audio 305 "}));
    CHECK(described.at(1).scrambled == false);
}

TEST_CASE("A service whose descriptors leave entries out says how many in one debug line", "[tsduck][details][counts]")
{
    ts::PAT association(1, true, transport, ts::PID_NIT);
    association.pmts[1] = 0x100;
    ts::PMT map(1, true, 1, 0x101);
    add_stream(map, 0x101, 0x06, {Bytes{0x56, 0x05, 'i', 't', 'a', 0x00, 0x77}, Bytes{0x0A, 0x05, 'i', 't', 'a', 0x00, 'x'}});
    ts::PMT whole(1, true, 2, 0x111);
    add_stream(whole, 0x111, 0x0F, {italian_audio});
    association.pmts[2] = 0x110;
    ts::DuckContext duck;
    qvn::testing::RecordingDiagnostics diagnostics;
    Bytes bytes;
    qvn::testing::append_tables(bytes, ts::PID_PAT, {&association});
    qvn::testing::append_tables(bytes, 0x100, {&map});
    qvn::testing::append_tables(bytes, 0x110, {&whole});
    adapters::ServiceProgrammes programmes(duck, diagnostics);
    feed_packets(programmes, bytes);

    const auto described = adapters::ServiceDetailsReader(diagnostics).read(duck, nullptr, &programmes);

    REQUIRE(described.size() == 2);
    REQUIRE(diagnostics.count(application::DiagnosticLevel::debug, "service.descriptors") == 1);
    CHECK(diagnostics.last_message("service.descriptors") == "Service 1 left out 1 descriptor entries and met 1 descriptors cut short.");
}

TEST_CASE("Without tables there is nothing to describe", "[tsduck][details]")
{
    ts::DuckContext duck;

    CHECK(adapters::ServiceDetailsReader().read(duck, nullptr, nullptr).empty());
}

TEST_CASE("The programme collection is complete once every listed service has its map", "[tsduck][details]")
{
    ts::DuckContext duck;
    ts::PAT association(1, true, transport, ts::PID_NIT);
    association.pmts[1] = 0x100;
    association.pmts[2] = 0x110;
    ts::PMT first(1, true, 1, 0x101);
    add_stream(first, 0x101, 0x1B);
    ts::PMT second(1, true, 2, 0x111);
    add_stream(second, 0x111, 0x03);
    adapters::ServiceProgrammes programmes(duck);
    const auto feed = [&](const Bytes& bytes) { feed_packets(programmes, bytes); };
    Bytes pat_packets;
    qvn::testing::append_tables(pat_packets, ts::PID_PAT, {&association});
    Bytes first_packets;
    qvn::testing::append_tables(first_packets, 0x100, {&first});
    Bytes second_packets;
    qvn::testing::append_tables(second_packets, 0x110, {&second});

    CHECK_FALSE(programmes.complete());
    feed(pat_packets);
    CHECK_FALSE(programmes.complete());
    feed(first_packets);
    CHECK_FALSE(programmes.complete());
    CHECK(programmes.programmes().size() == 1);
    feed(second_packets);
    CHECK(programmes.complete());
    CHECK(programmes.programmes().size() == 2);
}

TEST_CASE("A new association table forgets the maps of services it drops or moves", "[tsduck][details]")
{
    ts::DuckContext duck;
    ts::PAT before(1, true, transport, ts::PID_NIT);
    before.pmts[1] = 0x100;
    before.pmts[2] = 0x110;
    ts::PAT after(2, true, transport, ts::PID_NIT);
    after.pmts[1] = 0x200;
    ts::PMT first(1, true, 1, 0x101);
    add_stream(first, 0x101, 0x1B);
    ts::PMT second(1, true, 2, 0x111);
    add_stream(second, 0x111, 0x03);
    Bytes associations;
    qvn::testing::append_tables(associations, ts::PID_PAT, {&before});
    qvn::testing::append_tables(associations, ts::PID_PAT, {&after}, 1);
    REQUIRE(associations.size() == 2 * ts::PKT_SIZE);
    Bytes maps;
    qvn::testing::append_tables(maps, 0x100, {&first});
    qvn::testing::append_tables(maps, 0x110, {&second});
    adapters::ServiceProgrammes programmes(duck);
    const auto feed = [&](const Bytes& bytes, std::size_t from, std::size_t count) {
        feed_packets(programmes, std::span<const std::uint8_t>(bytes).subspan(from, count));
    };
    feed(associations, 0, ts::PKT_SIZE);
    feed(maps, 0, maps.size());
    REQUIRE(programmes.complete());
    REQUIRE(programmes.programmes().size() == 2);

    feed(associations, ts::PKT_SIZE, ts::PKT_SIZE);

    CHECK(programmes.programmes().empty());
    CHECK_FALSE(programmes.complete());
}

TEST_CASE("A programme map on a packet identifier an association gave up is no longer read, through two changes of association", "[tsduck][details]")
{
    ts::DuckContext duck;
    ts::PAT first_listing(1, true, transport, ts::PID_NIT);
    first_listing.pmts[1] = 0x100;
    first_listing.pmts[2] = 0x110;
    ts::PAT second_listing(2, true, transport, ts::PID_NIT);
    second_listing.pmts[1] = 0x200;
    ts::PAT third_listing(3, true, transport, ts::PID_NIT);
    third_listing.pmts[1] = 0x100;
    ts::PMT stale(1, true, 1, 0x101);
    add_stream(stale, 0x101, 0x1B);
    ts::PMT moved(1, true, 1, 0x201);
    add_stream(moved, 0x201, 0x1B);
    ts::PMT dropped(1, true, 2, 0x111);
    add_stream(dropped, 0x111, 0x03);
    adapters::ServiceProgrammes programmes(duck);
    const auto feed = [&](ts::PID pid, const ts::AbstractTable& table, std::uint8_t continuity) {
        Bytes bytes;
        qvn::testing::append_tables(bytes, pid, {&table}, continuity);
        feed_packets(programmes, bytes);
    };

    feed(ts::PID_PAT, first_listing, 0);
    feed(ts::PID_PAT, second_listing, 1);
    feed(0x100, stale, 0);
    feed(0x110, dropped, 0);
    CHECK(programmes.programmes().empty());
    feed(0x200, moved, 0);
    CHECK(programmes.programmes().size() == 1);

    feed(ts::PID_PAT, third_listing, 2);
    CHECK(programmes.programmes().empty());
    feed(0x100, stale, 1);
    CHECK(programmes.programmes().size() == 1);
    CHECK(programmes.complete());
}

TEST_CASE("Without programme maps a service keeps what its service table says and its streams stay unknown", "[tsduck][details]")
{
    ts::SDT services(true, 1, true, transport, network);
    describe(services, 1, 0x11, u"Rai", u"Uno HD", true);
    ts::DuckContext duck;

    const auto described = adapters::ServiceDetailsReader().read(duck, &services, nullptr);

    REQUIRE(described.size() == 1);
    const auto& details = described.at(1);
    CHECK(details.kind == domain::ServiceKind::television);
    CHECK(details.high_definition == true);
    CHECK(details.scrambled == true);
    CHECK(details.provider == "Rai");
    CHECK_FALSE(details.components.has_value());
}

TEST_CASE("A stream without a description table gives no services, whatever its length", "[tsduck][reader]")
{
    CHECK(adapters::TsServiceReader().read({}).error() == application::TunerError::no_signal);
    const Bytes partial(100, 0x47);
    CHECK(adapters::TsServiceReader().read(partial).error() == application::TunerError::no_signal);
}

TEST_CASE("A packet without the sync byte is dropped and a reader that saw nothing is not complete", "[tsduck][reader]")
{
    adapters::TsServiceReader reader;
    const std::array<std::uint8_t, domain::transport_packet_size> unsynchronised{};

    reader.feed(unsynchronised);

    CHECK_FALSE(reader.complete());
    CHECK(reader.services().error() == application::TunerError::no_signal);
}
