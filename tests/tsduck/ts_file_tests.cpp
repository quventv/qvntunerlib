#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <future>
#include <initializer_list>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "../support/quiet_parts.hpp"
#include "../support/recording_diagnostics.hpp"
#include "../support/recording_telemetry.hpp"
#include "../support/scratch_path.hpp"
#include "adapters/tsduck/ts_file_reception.hpp"
#include "adapters/tsduck/ts_file_tuner.hpp"
#include "application/silent_diagnostics.hpp"
#include "tsDuckContext.h"
#include "tsNIT.h"
#include "tsOneShotPacketizer.h"
#include "tsSDT.h"
#include "tsServiceDescriptor.h"
#include "tsTSPacket.h"

// TSDuck's headers undefine CHECK: Catch comes after them.
#include <catch2/catch_test_macros.hpp>

using namespace std::chrono_literals;
using qvn::adapters::RecordingPace;
using qvn::adapters::TsFileMultiplexStream;
using qvn::adapters::TsFileTuner;
using qvn::application::TunerError;
using qvn::domain::Frequency;
using qvn::domain::TerrestrialMultiplex;

namespace {

/// @brief Bytes of a recording.
using Bytes = std::vector<std::uint8_t>;

/// @brief The carrier the cases tune.
const TerrestrialMultiplex any_carrier(Frequency::from_hertz(474'000'000).value(), 8'000'000u, std::nullopt);

/// @brief Makes the port of a case that reads no diagnostics.
std::shared_ptr<qvn::application::Diagnostics> silent_port()
{
    return std::make_shared<qvn::application::SilentDiagnostics>();
}

/// @brief Owns a temporary recording for one case.
class Recording final {
public:
    /// @brief Writes the recording.
    /// @param bytes The contents.
    /// @param name The label of the directory; the directory itself is unique.
    explicit Recording(const Bytes& bytes, const std::string& name)
        : directory_(qvn::testing::ScratchPath("qvn-" + name).path()),
          path_(directory_ / "recording.ts")
    {
        if (!std::filesystem::create_directory(directory_)) { throw std::runtime_error("Cannot reserve recording fixture directory"); }
        try {
            std::ofstream file(path_, std::ios::binary);
            file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
            file.close();
            if (!file) { throw std::runtime_error("Cannot write recording fixture"); }
        } catch (...) {
            remove();
            throw;
        }
    }

    /// @brief Removes the recording.
    ~Recording() { remove(); }
    Recording(const Recording&) = delete;
    Recording& operator=(const Recording&) = delete;

    /// @brief Names the recording.
    /// @return The path of the file.
    [[nodiscard]] const std::filesystem::path& path() const { return path_; }

private:
    /// @brief Removes the file and its directory, whatever is left.
    void remove() noexcept
    {
        std::error_code ignored;
        std::filesystem::remove(path_, ignored);
        std::filesystem::remove(directory_, ignored);
    }

    /// @brief The directory of the recording.
    std::filesystem::path directory_;
    /// @brief The file of the recording.
    std::filesystem::path path_;
};

/// @brief Appends the packets of a table.
/// @param bytes The recording.
/// @param table The table.
/// @param pid The packet identifier.
void append(Bytes& bytes, const ts::AbstractTable& table, ts::PID pid)
{
    ts::DuckContext duck;
    ts::OneShotPacketizer packetizer(duck, pid);
    packetizer.addTable(duck, table);
    ts::TSPacketVector packets;
    packetizer.getPackets(packets);
    for (const ts::TSPacket& packet : packets) {
        bytes.insert(bytes.end(), packet.b, packet.b + ts::PKT_SIZE);
    }
}

/// @brief Appends null packets.
/// @param bytes The recording.
/// @param packets How many packets.
void fill(Bytes& bytes, std::size_t packets)
{
    for (std::size_t at = 0; at < packets; ++at) {
        bytes.insert(bytes.end(), ts::NullPacket.b, ts::NullPacket.b + ts::PKT_SIZE);
    }
}

/// @brief Gets a descriptor 0x83 body preceded by a private data specifier.
/// @param specifier The specifier.
/// @param body The body.
/// @return The bytes of both descriptors.
Bytes under(std::uint32_t specifier, std::initializer_list<std::uint8_t> body)
{
    Bytes bytes{0x5F, 0x04, static_cast<std::uint8_t>(specifier >> 24), static_cast<std::uint8_t>(specifier >> 16),
        static_cast<std::uint8_t>(specifier >> 8), static_cast<std::uint8_t>(specifier)};
    bytes.insert(bytes.end(), body);
    return bytes;
}

/// @brief The private data specifier of the channel numbers.
constexpr std::uint32_t eacem = 0x00000028;

/// @brief Builds a multiplex of two services with an optional network table.
/// @param numbers The descriptors of the own transport stream in the network table; none for no network table.
/// @param other_network The descriptors of a transport stream of another original network.
/// @return The packets.
Bytes described_multiplex(std::span<const std::uint8_t> numbers, std::span<const std::uint8_t> other_network = {})
{
    ts::DuckContext duck;
    ts::SDT description(true, 1, true, 203, 8572);
    for (const auto& [service, name] : std::map<std::uint16_t, std::u16string>{{1551, u"Rai 1"}, {1552, u"Rai 2"}}) {
        description.services[service].descs.add(duck, ts::ServiceDescriptor(1, u"Rai", ts::UString(name)));
    }
    ts::NIT network(true, 1, true, 12289);
    if (!numbers.empty()) { network.transports[ts::TransportStreamId(203, 8572)].descs.add(numbers.data(), numbers.size()); }

    if (!other_network.empty()) { network.transports[ts::TransportStreamId(203, 8573)].descs.add(other_network.data(), other_network.size()); }

    Bytes bytes;
    append(bytes, description, 0x11);
    if (!numbers.empty()) {
        append(bytes, network, 0x10);
    }
    fill(bytes, 4);
    return bytes;
}

/// @brief Builds two packets with a clock reference each, apart by a number of packets.
/// @param ticks_between The ticks between the two references.
/// @param packets_between The packets between the two references.
/// @return The packets.
Bytes clocked(std::uint64_t ticks_between, std::size_t packets_between)
{
    Bytes bytes;
    for (int reference = 0; reference < 2; ++reference) {
        ts::TSPacket packet = ts::NullPacket;
        packet.setPID(0x100);
        packet.setPCR(1'000 + static_cast<std::uint64_t>(reference) * ticks_between, true);
        bytes.insert(bytes.end(), packet.b, packet.b + ts::PKT_SIZE);
        if (reference == 0) {
            fill(bytes, packets_between - 1);
        }
    }
    return bytes;
}

/// @brief Counts stream outcome notifications.
class CountStreamDiagnostic final : public qvn::application::StreamDiagnostic {
public:
    /// @inheritdoc
    void ended() noexcept override { ++normal; }
    /// @inheritdoc
    void failed(TunerError reason, std::string_view) noexcept override { last = reason; ++failures; }
    /// @brief How many streams ended normally.
    std::atomic<int> normal{0};
    /// @brief How many streams failed.
    std::atomic<int> failures{0};
    /// @brief The reason of the last failure.
    std::atomic<TunerError> last{TunerError::busy};
};

} // namespace

TEST_CASE("Independent recordings with the same label retain their own contents and cleanup", "[tsduck][file]")
{
    const Recording first(Bytes{1, 2}, "shared-label");
    std::filesystem::path retired;
    {
        const Recording second(Bytes{3, 4, 5}, "shared-label");
        retired = second.path();
        REQUIRE(first.path() != retired);
        CHECK(std::filesystem::file_size(first.path()) == 2);
        CHECK(std::filesystem::file_size(retired) == 3);
        CHECK(std::ifstream(first.path(), std::ios::binary).get() == 1);
        CHECK(std::ifstream(retired, std::ios::binary).get() == 3);
    }
    CHECK_FALSE(std::filesystem::exists(retired.parent_path()));
    CHECK(std::filesystem::exists(first.path()));
}

TEST_CASE("A recording lists the services it describes, numbered as its network says", "[tsduck][file]")
{
    const Bytes numbers = under(eacem, {0x83, 0x04, 0x06, 0x0F, 0xFC, 0x01});
    const Recording recording(described_multiplex(numbers), "numbered");
    TsFileTuner tuner(recording.path(), silent_port());

    REQUIRE(tuner.tune(any_carrier, nullptr).has_value());
    const auto services = tuner.read_services();

    REQUIRE(services.has_value());
    REQUIRE(services->size() == 2);
    CHECK((*services)[0].name == "Rai 1");
    CHECK((*services)[0].original_network == 8572);
    CHECK((*services)[0].transport_stream == 203);
    REQUIRE((*services)[0].lcn.has_value());
    CHECK((*services)[0].lcn->value() == 1);
    CHECK_FALSE((*services)[1].lcn.has_value());
}

TEST_CASE("Channel numbers belong to the original network as well as the transport and service", "[tsduck][file]")
{
    const Bytes own = under(eacem, {0x83, 0x04, 0x06, 0x0F, 0xFC, 0x01});
    const Bytes other = under(eacem, {0x83, 0x08, 0x06, 0x0F, 0xFC, 0x07, 0x06, 0x10, 0xFC, 0x08});
    const Recording recording(described_multiplex(own, other), "other-network-lcn");
    const auto services = TsFileTuner(recording.path(), silent_port()).read_services();
    REQUIRE(services);
    REQUIRE(services->size() == 2);
    REQUIRE((*services)[0].lcn);
    CHECK((*services)[0].lcn->value() == 1);
    CHECK_FALSE((*services)[1].lcn);
}

TEST_CASE("A descriptor 0x83 under another private data specifier or with no specifier numbers nothing", "[tsduck][file][numbering]")
{
    const Bytes foreign = under(0x00000099, {0x83, 0x04, 0x06, 0x0F, 0xFC, 0x01});
    const Bytes bare{0x83, 0x04, 0x06, 0x10, 0xFC, 0x02};
    const Recording other(described_multiplex(foreign), "foreign-specifier");
    const Recording none(described_multiplex(bare), "no-specifier");

    const auto foreign_services = TsFileTuner(other.path(), silent_port()).read_services();
    const auto bare_services = TsFileTuner(none.path(), silent_port()).read_services();

    REQUIRE(foreign_services);
    REQUIRE(bare_services);
    REQUIRE(foreign_services->size() == 2);
    REQUIRE(bare_services->size() == 2);
    CHECK_FALSE((*foreign_services)[0].lcn);
    CHECK_FALSE((*bare_services)[1].lcn);
}

TEST_CASE("A service the network marks as not visible gets no number from its entry", "[tsduck][file][numbering]")
{
    const Bytes hidden = under(eacem, {0x83, 0x08, 0x06, 0x0F, 0x7C, 0x01, 0x06, 0x10, 0xFC, 0x02});
    const Recording recording(described_multiplex(hidden), "hidden-lcn");

    const auto services = TsFileTuner(recording.path(), silent_port()).read_services();

    REQUIRE(services);
    REQUIRE(services->size() == 2);
    CHECK_FALSE((*services)[0].lcn);
    REQUIRE((*services)[1].lcn);
    CHECK((*services)[1].lcn->value() == 2);
}

TEST_CASE("A recording with no network table still lists its services, unnumbered", "[tsduck][file]")
{
    const Recording recording(described_multiplex({}), "unnumbered");

    const auto services = TsFileTuner(recording.path(), silent_port()).read_services();

    REQUIRE(services.has_value());
    REQUIRE(services->size() == 2);
    CHECK_FALSE((*services)[0].lcn.has_value());
}

TEST_CASE("A file that is missing, too short, no transport stream or without tables is refused by name", "[tsduck][file]")
{
    const Recording words(Bytes(1000, 'a'), "words");
    const Recording brief(Bytes(188, 0x47), "brief");
    Bytes bare;
    fill(bare, 3);
    const Recording silent(bare, "silent");

    CHECK(TsFileTuner("qvn-no-such.ts", silent_port()).tune(any_carrier, nullptr).error() == TunerError::gone);
    CHECK(TsFileTuner("qvn-no-such.ts", silent_port()).read_services().error() == TunerError::gone);
    CHECK(TsFileTuner(words.path(), silent_port()).tune(any_carrier, nullptr).error() == TunerError::no_signal);
    CHECK(TsFileTuner(brief.path(), silent_port()).tune(any_carrier, nullptr).error() == TunerError::no_signal);
    CHECK(TsFileTuner(silent.path(), silent_port()).tune(any_carrier, nullptr).has_value());
    CHECK(TsFileTuner(silent.path(), silent_port()).read_services().error() == TunerError::no_service_table);
}

TEST_CASE("A recording whose packets carry no service table says so once, and a described or empty one says nothing", "[tsduck][file]")
{
    Bytes bare;
    fill(bare, 3);
    const Recording silent(bare, "untabled");
    const Recording described(described_multiplex({}), "tabled");
    const Recording empty(Bytes(100, 0x47), "packetless");
    const auto diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();

    TsFileTuner untabled(silent.path(), diagnostics);
    const auto refused = untabled.read_services();
    REQUIRE_FALSE(refused);
    CHECK(refused.error() == TunerError::no_service_table);
    CHECK(untabled.last_failure() == "tuner.no_service_table");
    CHECK(diagnostics->count(qvn::application::DiagnosticLevel::warning, "tuner.no_service_table") == 1);
    CHECK(diagnostics->count(qvn::application::DiagnosticLevel::warning) == 1);

    TsFileTuner tabled(described.path(), diagnostics);
    CHECK(tabled.read_services());
    CHECK(tabled.last_failure().empty());
    TsFileTuner packetless(empty.path(), diagnostics);
    CHECK(packetless.read_services().error() == TunerError::no_signal);
    CHECK(packetless.last_failure().empty());
    CHECK(diagnostics->count(qvn::application::DiagnosticLevel::warning) == 1);
    CHECK_THROWS_AS(TsFileTuner(silent.path(), nullptr), std::invalid_argument);
}

TEST_CASE("The pace comes from two clock references of one stream, else the fallback", "[tsduck][file]")
{
    // 100 packets in 2,700,000 ticks, a tenth of a second.
    CHECK(RecordingPace().bits_per_second(clocked(2'700'000, 100)) == 100u * 188 * 8 * 10);
    CHECK(RecordingPace().bits_per_second(clocked(1, 100)) == RecordingPace::fallback_bits_per_second);
    CHECK(RecordingPace().bits_per_second(clocked(0, 100)) == RecordingPace::fallback_bits_per_second);
    CHECK(RecordingPace().bits_per_second({}) == RecordingPace::fallback_bits_per_second);
}

TEST_CASE("A single recording backend refuses an out-of-range reception index", "[tsduck][file]")
{
    qvn::application::PacketFanOut packets(1024);
    qvn::testing::RecordingTelemetry telemetry;
    qvn::application::GuideStore events(8, telemetry);
    qvn::application::SignalBoard signal(1);
    const qvn::testing::QuietParts quiet(events, signal);
    qvn::adapters::TsFileReception reception("unused", quiet.parts());
    CHECK_THROWS_AS(reception.stream(1, packets), std::out_of_range);
    CHECK(reception.stream(0, packets));
}

TEST_CASE("A replay publishes the recording again and again until it is stopped, at its pace", "[tsduck][file]")
{
    Bytes bytes;
    fill(bytes, 50);
    const Recording recording(bytes, "loop");
    qvn::application::PacketFanOut packets(64 * 1024 * 1024);
    qvn::testing::RecordingTelemetry telemetry;
    qvn::application::GuideStore events(8, telemetry);
    qvn::application::SignalBoard signal(1);
    const qvn::testing::QuietParts quiet(events, signal);
    TsFileMultiplexStream stream(recording.path(), packets, quiet.parts(), 0);
    const auto reader = packets.subscribe();

    const auto began = std::chrono::steady_clock::now();
    REQUIRE(stream.start(any_carrier).has_value());
    std::size_t received = 0;
    while (received < bytes.size() * 20 && std::chrono::steady_clock::now() - began < 10s) {
        if (const auto chunk = reader->read(100ms)) {
            received += chunk->size();
        }
    }
    const auto took = std::chrono::steady_clock::now() - began;
    CHECK(signal.read(0).has_value());
    stream.stop();

    CHECK(received >= bytes.size() * 20);
    // The fallback rate requires at least 75 ms.
    CHECK(took >= 60ms);
    CHECK_FALSE(signal.read(0).has_value());
}

TEST_CASE("Stopping a slow recorded replay does not wait for its next packet deadline", "[tsduck][file]")
{
    const Recording recording(clocked(108'000'000, 100), "slow-stop");
    qvn::application::PacketFanOut packets(1024 * 1024);
    qvn::testing::RecordingTelemetry telemetry;
    qvn::application::GuideStore events(8, telemetry);
    qvn::application::SignalBoard signal(1);
    const qvn::testing::QuietParts quiet(events, signal);
    TsFileMultiplexStream stream(recording.path(), packets, quiet.parts(), 0);
    const auto reader = packets.subscribe();

    REQUIRE(stream.start(any_carrier));
    REQUIRE(reader->read(1s));
    const auto began = std::chrono::steady_clock::now();
    stream.stop();

    CHECK(std::chrono::steady_clock::now() - began < 1s);
    CHECK_FALSE(signal.read(0).has_value());
    const auto ended = reader->read(0ms);
    REQUIRE_FALSE(ended);
    CHECK(ended.error() == qvn::application::StreamEnd::source_ended);
}

TEST_CASE("Replay reports normal shutdown and callback failures without throwing from its thread", "[tsduck][file][diagnostic]")
{
    Bytes bytes;
    fill(bytes, 50);
    const Recording recording(bytes, "diagnostic");
    const auto run = [&](bool packet_fails, bool end_fails) {
        auto diagnostic = std::make_shared<CountStreamDiagnostic>();
        std::promise<void> received;
        std::atomic_flag announced{};
        auto ready = received.get_future();
        qvn::application::IgnoredTime ignored;
        qvn::adapters::StreamOutput output{
            [&](std::span<const std::uint8_t>) {
                if (!announced.test_and_set()) { received.set_value(); }
                if (packet_fails) { throw std::runtime_error("packet"); }
            },
            [](qvn::application::GuideEvent) {},
            [](const qvn::application::SignalReading&) {},
            [&] { if (end_fails) { throw std::runtime_error("end"); } },
            ignored,
            diagnostic,
        };
        TsFileMultiplexStream stream(recording.path(), std::move(output));
        REQUIRE(stream.start(any_carrier));
        REQUIRE(ready.wait_for(2s) == std::future_status::ready);
        stream.stop();
        CHECK(diagnostic->failures == (packet_fails || end_fails ? 1 : 0));
        CHECK(diagnostic->normal == (packet_fails || end_fails ? 0 : 1));
        if (packet_fails || end_fails) { CHECK(diagnostic->last == TunerError::failed); }
    };
    run(false, false);
    run(true, false);
    run(false, true);
}

TEST_CASE("Duplicate broadcast channel numbers resolve identically for both service orders", "[tsduck][file][numbering]")
{
    const Bytes duplicate = under(eacem, {0x83, 0x08, 0x06, 0x0F, 0xFC, 0x01, 0x06, 0x10, 0xFC, 0x01});
    const Recording recording(described_multiplex(duplicate), "duplicate-lcn");
    TsFileTuner tuner(recording.path(), silent_port());
    REQUIRE(tuner.tune(any_carrier, nullptr));
    auto services = tuner.read_services();
    REQUIRE(services);
    REQUIRE(services->size() == 2);
    REQUIRE((*services)[0].lcn);
    REQUIRE((*services)[1].lcn);
    CHECK((*services)[0].lcn->value() == 1);
    CHECK((*services)[1].lcn->value() == 1);
    const auto first = qvn::application::ChannelNumbering().number(*services);
    std::ranges::reverse(*services);
    const auto second = qvn::application::ChannelNumbering().number(*services);
    REQUIRE(first.size() == 2);
    REQUIRE(second.size() == 2);
    CHECK(first[0].number == 1);
    CHECK(first[0].service.service.value() == 1551);
    CHECK(first[1].number == 2);
    CHECK(first[1].service.service.value() == 1552);
    CHECK(second[0].service.service == first[0].service.service);
    CHECK(second[0].number == first[0].number);
    CHECK(second[1].service.service == first[1].service.service);
    CHECK(second[1].number == first[1].number);
}

TEST_CASE("A replay whose recording shrinks below one packet ends instead of spinning", "[tsduck][file][diagnostic]")
{
    Bytes bytes;
    fill(bytes, 50);
    const Recording recording(bytes, "shortened");
    std::promise<void> ended;
    auto done = ended.get_future();
    std::error_code resized;
    auto diagnostic = std::make_shared<CountStreamDiagnostic>();
    qvn::application::IgnoredTime ignored;
    qvn::adapters::StreamOutput output{
        [](std::span<const std::uint8_t>) {},
        [](qvn::application::GuideEvent) {},
        [&](const qvn::application::SignalReading&) { std::filesystem::resize_file(recording.path(), 1, resized); },
        [&] { ended.set_value(); },
        ignored,
        diagnostic,
    };
    TsFileMultiplexStream stream(recording.path(), std::move(output));
    REQUIRE(stream.start(any_carrier));
    const auto completed = done.wait_for(10s);
    stream.stop();
    REQUIRE_FALSE(resized);
    CHECK(completed == std::future_status::ready);
    CHECK(diagnostic->failures == 1);
    CHECK(diagnostic->normal == 0);
}
