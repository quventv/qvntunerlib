#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <fstream>
#include <future>
#include <iterator>
#include <limits>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <spdlog/logger.h>
#include <spdlog/sinks/ostream_sink.h>

#include "../support/present.hpp"
#include "application/multiplex_key.hpp"
#include "host/file_lineup_persistence.hpp"
#include "scratch_path.hpp"

#if defined(__linux__)
#include <unistd.h>
#endif

namespace {

using namespace qvn;
namespace fs = std::filesystem;

/// @brief A store over a folder of its own, a log it keeps and the file it writes.
class SnapshotFixture final {
public:
    /// @brief Makes the folder and opens the store.
    SnapshotFixture() : directory(qvn::testing::ScratchPath("qvn-lineup").path()),
        logger(std::make_shared<spdlog::logger>("fixture", std::make_shared<spdlog::sinks::ostream_sink_mt>(messages))), store(directory, logger)
    {
        if (!fs::create_directory(directory)) { throw std::runtime_error("cannot create snapshot fixture directory"); }
    }
    /// @brief Removes the folder.
    ~SnapshotFixture()
    {
        std::error_code ignored;
        fs::permissions(directory, fs::perms::owner_all, fs::perm_options::add, ignored);
        fs::remove_all(directory, ignored);
    }
    /// @brief Gets the snapshot file.
    /// @return The path.
    [[nodiscard]] fs::path file() const { return directory / "lineup.json"; }
    /// @brief Writes the snapshot file.
    /// @param text The bytes.
    void write(std::string_view text) const { std::ofstream(file(), std::ios::binary) << text; }
    /// @brief Reads the snapshot file.
    /// @return The bytes.
    [[nodiscard]] std::string bytes() const
    {
        std::ifstream input(file(), std::ios::binary);
        return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
    }
    /// @brief The folder.
    fs::path directory;
    /// @brief The lines the logger wrote.
    std::ostringstream messages;
    /// @brief The logger of the store.
    std::shared_ptr<spdlog::logger> logger;
    /// @brief The store.
    host::FileLineupPersistence store;
};

/// @brief Makes a channel.
/// @param service The service identifier.
/// @param number The assigned number.
/// @param carrier The carrier.
/// @return The channel.
application::Channel channel(std::uint16_t service, std::uint32_t number, std::shared_ptr<const domain::Multiplex> carrier)
{
    return {{application::ScannedService{12, 34, domain::ServiceId(service), domain::Lcn::from(1).value(), "Canale \xC3\xA8 " + std::to_string(service)}, number}, std::move(carrier)};
}

/// @brief Makes a terrestrial carrier.
/// @return The carrier.
std::shared_ptr<const domain::Multiplex> terrestrial()
{
    return std::make_shared<domain::TerrestrialMultiplex>(domain::Frequency::from_hertz(546'000'000).value(), 8'000'000, std::nullopt);
}

/// @brief The carrier of the reference entry.
constexpr std::string_view terrestrial_carrier = R"({"delivery":"terrestrial","frequency":546000000,"bandwidth":8000000,"generation":1,"plp":null})";

/// @brief Writes the entry the hostile cases start from.
/// @return The entry.
std::string valid_entry()
{
    return std::string(R"({"number":1,"network":12,"transport":34,"service":1,"lcn":1,"name":"A","carrier":)") + std::string(terrestrial_carrier) + "}";
}

/// @brief Wraps entries in a snapshot of the current version.
/// @param entries The comma-separated entries.
/// @return The snapshot.
std::string snapshot_of(std::string_view entries)
{
    return R"({"version":2,"scanGeneration":3,"channels":[)" + std::string(entries) + "]}";
}

/// @brief Replaces the single occurrence of one field of the valid entry.
/// @param field The exact text to replace.
/// @param replacement The text written in its place.
/// @return The altered entry.
std::string altered(std::string_view field, std::string_view replacement)
{
    std::string entry = valid_entry();
    const auto at = entry.find(field);
    REQUIRE(at != std::string::npos);
    REQUIRE(entry.find(field, at + 1) == std::string::npos);
    entry.replace(at, field.size(), replacement);
    return entry;
}

/// @brief Writes distinct valid channels on one carrier.
/// @param count The number of channels.
/// @return The comma-separated entries.
std::string numbered_entries(std::size_t count)
{
    std::string entries;
    for (std::size_t at = 1; at <= count; ++at) {
        if (at != 1) { entries += ','; }
        entries += R"({"number":)" + std::to_string(at) + R"(,"network":12,"transport":34,"service":)" + std::to_string(at)
            + R"(,"lcn":null,"name":"A","carrier":{"delivery":"atsc","frequency":546000000}})";
    }
    return entries;
}

/// @brief Gives a service every kind of component and every optional fact.
/// @return The channel.
application::Channel described_channel()
{
    using namespace domain;
    auto described = channel(1, 1, terrestrial());
    auto& details = described.numbered.service.details;
    details.service_type = 0x19;
    details.kind = ServiceKind::television;
    details.provider = "Rai";
    details.scrambled = false;
    details.high_definition = true;
    auto& components = details.components.emplace();
    components.push_back(std::make_shared<const VideoComponent>(256, VideoCodec::h264));
    components.push_back(std::make_shared<const AudioComponent>(257, AudioCodec::aac, "ita", AudioPurpose::visual_commentary));
    components.push_back(std::make_shared<const SubtitleComponent>(258, "fra", SubtitleStyle::hard_of_hearing, 4, 5));
    components.push_back(std::make_shared<const TeletextComponent>(259, "deu", TeletextPurpose::subtitles, 777));
    components.push_back(std::make_shared<const DataComponent>(260, 11));
    return described;
}

/// @brief Names a component in one line.
class ComponentLine final : public domain::ServiceComponentVisitor<std::string> {
public:
    /// @inheritdoc
    std::string visit(const domain::VideoComponent& component) override { return "video " + n(component.pid()) + " " + n(static_cast<int>(component.codec())); }
    /// @inheritdoc
    std::string visit(const domain::AudioComponent& component) override
    {
        return "audio " + n(component.pid()) + " " + n(static_cast<int>(component.codec())) + " " + component.language().text() + " " + n(static_cast<int>(component.purpose()));
    }
    /// @inheritdoc
    std::string visit(const domain::SubtitleComponent& component) override
    {
        return "subtitle " + n(component.pid()) + " " + component.language().text() + " " + n(static_cast<int>(component.style())) + " " +
            n(component.composition_page()) + " " + n(component.ancillary_page());
    }
    /// @inheritdoc
    std::string visit(const domain::TeletextComponent& component) override
    {
        return "teletext " + n(component.pid()) + " " + component.language().text() + " " + n(static_cast<int>(component.purpose())) + " " + n(component.page());
    }
    /// @inheritdoc
    std::string visit(const domain::DataComponent& component) override { return "data " + n(component.pid()) + " " + n(component.stream_type()); }

private:
    /// @brief Writes a number.
    /// @param value The number.
    /// @return Its digits.
    static std::string n(int value) { return std::to_string(value); }
};

/// @brief Names every component of a service, one line each.
/// @param details The details.
/// @return The lines.
std::vector<std::string> lines_of(const domain::ServiceDetails& details)
{
    std::vector<std::string> lines;
    ComponentLine visitor;
    for (const auto& component : details.components.value_or(std::vector<std::shared_ptr<const domain::ServiceComponent>>{})) { lines.push_back(component->accept(visitor)); }
    return lines;
}

/// @brief Gives small limits, so that each bound is proved at its exact value without a large file.
/// @return The limits.
host::LineupSnapshotLimits small_limits()
{
    host::LineupSnapshotLimits limits;
    limits.bytes = std::size_t{1024} * 1024;
    limits.channels = 3;
    limits.name = 16;
    limits.components = 2;
    return limits;
}

} // namespace

TEST_CASE("Lineup snapshots round-trip every delivery and preserve assigned numbers and duplicate LCNs", "[host][persistence]")
{
    SnapshotFixture fixture;
    const auto frequency = domain::Frequency::from_hertz(546'000'000).value();
    const auto satellite = domain::Frequency::from_hertz(11'700'000'000).value();
    const std::vector<application::Channel> channels{
        channel(1, 1, terrestrial()),
        channel(2, 1024, std::make_shared<domain::TerrestrialMultiplex>(frequency, 7'000'000, std::nullopt, domain::TerrestrialGeneration::second)),
        channel(3, 1025, std::make_shared<domain::TerrestrialMultiplex>(frequency, 8'000'000, domain::Plp::from(255).value())),
        channel(4, 1026, std::make_shared<domain::CableMultiplex>(frequency, 6'900'000)),
        channel(5, 1027, std::make_shared<domain::SatelliteMultiplex>(satellite, domain::Polarisation::vertical, 27'500'000, domain::SatelliteGeneration::first)),
        channel(6, 1028, std::make_shared<domain::SatelliteMultiplex>(satellite, domain::Polarisation::right, 29'500'000, domain::SatelliteGeneration::second)),
        channel(7, 1029, std::make_shared<domain::AtscMultiplex>(frequency)),
    };
    REQUIRE(fixture.store.save(channels).has_value());
    REQUIRE(fs::exists(fixture.file()));
    host::FileLineupPersistence reopened(fixture.directory, fixture.logger);
    const auto restored = reopened.load();
    REQUIRE(restored.size() == channels.size());
    application::MultiplexKeyReader reader;
    for (std::size_t at = 0; at < channels.size(); ++at) {
        INFO(at);
        CHECK(restored[at].numbered.number == channels[at].numbered.number);
        CHECK(restored[at].numbered.service.service == channels[at].numbered.service.service);
        CHECK(restored[at].numbered.service.original_network == 12);
        CHECK(restored[at].numbered.service.transport_stream == 34);
        CHECK(restored[at].numbered.service.lcn == domain::Lcn::from(1).value());
        CHECK(restored[at].numbered.service.name == channels[at].numbered.service.name);
        CHECK(reader.read(*restored[at].carrier) == reader.read(*channels[at].carrier));
    }
    CHECK(fixture.messages.str().empty());
}

TEST_CASE("A 5000-service scan survives restart without renumbering", "[host][persistence]")
{
    SnapshotFixture fixture;
    std::vector<application::Channel> channels;
    const auto carrier = terrestrial();
    for (std::uint16_t i = 1; i <= 5000; ++i) { channels.push_back(channel(i, static_cast<std::uint32_t>(i) + 1023, carrier)); }
    REQUIRE(fixture.store.save(channels).has_value());
    const auto loaded = fixture.store.load();
    REQUIRE(loaded.size() == 5000);
    CHECK(loaded.front().numbered.number == 1024);
    CHECK(loaded.back().numbered.number == 6023);
    CHECK(loaded.back().numbered.service.service.value() == 5000);
    CHECK(fixture.messages.str().empty());
}

TEST_CASE("A missing snapshot is empty; malformed and future versions are preserved aside", "[host][persistence]")
{
    SnapshotFixture fixture;
    CHECK(fixture.store.load().empty());
    CHECK(fixture.messages.str().empty());
    fixture.write(R"({"version":99,"channels":[]})");
    CHECK(fixture.store.load().empty());
    CHECK_FALSE(fs::exists(fixture.file()));
    CHECK(fs::exists(fixture.directory / "lineup.json.rejected"));
    const auto warned = fixture.messages.str();
    REQUIRE_FALSE(warned.empty());
    CHECK_THAT(warned, Catch::Matchers::ContainsSubstring("malformed or unsupported"));
    fixture.write(R"({"version":1,"channels":[)");
    CHECK(fixture.store.load().empty());
    CHECK(fs::exists(fixture.directory / "lineup.json.rejected.1"));
    CHECK(fixture.messages.str() == warned);
}

TEST_CASE("An abandoned temporary snapshot and an empty scan leave the old complete file intact", "[host][persistence]")
{
    SnapshotFixture fixture;
    const std::vector channels{channel(1, 1, terrestrial())};
    REQUIRE(fixture.store.save(channels).has_value());
    const auto old = fixture.bytes();
    REQUIRE_FALSE(old.empty());
    std::ofstream(fixture.directory / "lineup.json.tmp.power-cut") << R"({"version":1,"channels":[)";
    REQUIRE(fixture.store.save({}).has_value());
    CHECK(fixture.bytes() == old);
    const auto loaded = fixture.store.load();
    REQUIRE(loaded.size() == 1);
    CHECK(loaded[0].numbered.service.service.value() == 1);
}

TEST_CASE("Duplicate assigned numbers, missing generation, oversized or nested data are refused as whole snapshots", "[host][persistence]")
{
    SnapshotFixture fixture;
    const std::string entry = R"({"number":1,"network":12,"transport":34,"service":1,"lcn":1,"name":"A","carrier":{"delivery":"terrestrial","frequency":546000000,"bandwidth":8000000,"generation":1,"plp":null}})";
    const std::string prefix = R"({"version":1,"channels":[)";
    fixture.write(prefix + entry + "," + entry + "]}");
    CHECK(fixture.store.load().empty());
    fixture.write(R"({"version":1,"channels":[{"number":1,"network":12,"transport":34,"service":1,"lcn":1,"name":"A","carrier":{"delivery":"terrestrial","frequency":546000000,"bandwidth":8000000,"plp":null}}]})");
    CHECK(fixture.store.load().empty());
    fixture.write(R"({"version":1,"version":1,"channels":[]})");
    CHECK(fixture.store.load().empty());
    fixture.write(std::string(32, '[') + std::string(32, ']'));
    CHECK(fixture.store.load().empty());
    fixture.write(std::string(16 * 1024 * 1024 + 1, ' '));
    CHECK(fixture.store.load().empty());
    CHECK(fs::exists(fixture.directory / "lineup.json.rejected.4"));
}

TEST_CASE("A filesystem refusal returns a named error for the caller without throwing", "[host][persistence]")
{
    SnapshotFixture fixture;
    const std::vector channels{channel(1, 1, terrestrial())};
    // A directory at the destination refuses atomic replacement everywhere.
    REQUIRE(fs::create_directory(fixture.file()));
    const auto refused = fixture.store.save(channels);
    REQUIRE_FALSE(refused.has_value());
    CHECK(refused.error().find("snapshot") != std::string_view::npos);
    CHECK_FALSE(fixture.store.save(channels).has_value());
    CHECK(fixture.messages.str().empty());
    CHECK(fs::is_directory(fixture.file()));
}

#if defined(__linux__)
TEST_CASE("A read-only data directory preserves the last valid snapshot and returns a refusal", "[host][persistence]")
{
    if (geteuid() == 0) { SKIP("Permission enforcement requires an ordinary user"); }
    SnapshotFixture fixture;
    const std::vector old{channel(1, 1, terrestrial())};
    const std::vector newer{channel(2, 2, terrestrial())};
    REQUIRE(fixture.store.save(old).has_value());
    const auto bytes = fixture.bytes();
    fs::permissions(fixture.directory, fs::perms::owner_read | fs::perms::owner_exec);
    CHECK_FALSE(fixture.store.save(newer).has_value());
    CHECK_FALSE(fixture.store.save(newer).has_value());
    CHECK(fixture.messages.str().empty());
    CHECK(fixture.bytes() == bytes);
    const auto restored = fixture.store.load();
    REQUIRE(restored.size() == 1);
    CHECK(restored.front().numbered.service.service.value() == 1);
}
#endif

TEST_CASE("A legacy line-up and each accepted scan generation survive reopening", "[host][lineup][generation]")
{
    SnapshotFixture fixture;
    fixture.write(R"({"version":1,"channels":[{"number":1,"network":12,"transport":34,"service":1,"lcn":1,"name":"A","carrier":{"delivery":"terrestrial","frequency":546000000,"bandwidth":8000000,"generation":1,"plp":null}}]})");
    const auto previous = fixture.store.load();
    REQUIRE(previous.size() == 1);
    CHECK(fixture.store.generation() == 0);
    REQUIRE((fixture.store.begin_scan(previous) == 1));
    host::FileLineupPersistence reopened(fixture.directory, fixture.logger);
    auto restored = reopened.load();
    REQUIRE(restored.size() == 1);
    CHECK(reopened.generation() == 1);
    CHECK(restored.front().numbered.service.name == "A");
    REQUIRE((reopened.begin_scan(restored) == 2));
    REQUIRE(reopened.save({}));
    host::FileLineupPersistence after_abort(fixture.directory, fixture.logger);
    CHECK(after_abort.load().size() == 1);
    CHECK(after_abort.generation() == 2);
    REQUIRE((after_abort.begin_scan(after_abort.load()) == 3));
}

TEST_CASE("An empty first scan persists its generation and a failed write never advances it", "[host][lineup][generation]")
{
    SnapshotFixture fixture;
    REQUIRE((fixture.store.begin_scan({}) == 1));
    host::FileLineupPersistence reopened(fixture.directory, fixture.logger);
    CHECK(reopened.load().empty());
    CHECK(reopened.generation() == 1);
    fixture.write(R"({"version":2,"scanGeneration":18446744073709551615,"channels":[]})");
    const auto saturated = fixture.bytes();
    host::FileLineupPersistence exhausted(fixture.directory, fixture.logger);
    CHECK(exhausted.load().empty());
    const auto maximum = (std::numeric_limits<std::uint64_t>::max)();
    CHECK(exhausted.generation() == maximum);
    const auto overflow = exhausted.begin_scan({});
    REQUIRE_FALSE(overflow);
    CHECK(overflow.error() == qvn::application::ScanGenerationError::exhausted);
    CHECK(exhausted.generation() == maximum);
    CHECK(fixture.bytes() == saturated);
    CHECK(fs::remove(fixture.file()));
    REQUIRE(fs::create_directory(fixture.file()));
    const auto refused = reopened.begin_scan({});
    REQUIRE_FALSE(refused);
    CHECK(refused.error() == qvn::application::ScanGenerationError::storage_refused);
    CHECK(reopened.generation() == 1);

}

TEST_CASE("Concurrent generation reservations serialize through the same snapshot", "[host][lineup][generation]")
{
    SnapshotFixture fixture;
    auto one = std::async(std::launch::async, [&] { return fixture.store.begin_scan({}); });
    auto two = std::async(std::launch::async, [&] { return fixture.store.begin_scan({}); });
    const auto first = one.get();
    const auto second = two.get();
    REQUIRE(first);
    REQUIRE(second);
    CHECK((*first == 1 || *first == 2));
    CHECK((*second == 1 || *second == 2));
    CHECK(*first != *second);
    host::FileLineupPersistence reopened(fixture.directory, fixture.logger);
    CHECK(reopened.load().empty());
    CHECK(reopened.generation() == 2);
}

TEST_CASE("Version two snapshots refuse absent, fractional or out of range generations", "[host][lineup][generation]")
{
    SnapshotFixture fixture;
    for (const std::string_view invalid : {
        R"({"version":2,"channels":[]})",
        R"({"version":2,"scanGeneration":-1,"channels":[]})",
        R"({"version":2,"scanGeneration":1.5,"channels":[]})",
        R"({"version":2,"scanGeneration":18446744073709551616,"channels":[]})"}) {
        fixture.write(invalid);
        CHECK(fixture.store.load().empty());
        CHECK(fixture.store.generation() == 0);
        CHECK_FALSE(fs::exists(fixture.file()));
    }
}

TEST_CASE("A published but unflushed generation is refused and never reused", "[host][lineup][generation]")
{
    const SnapshotFixture fixture{};
    bool flush_failed = true;
    host::FileLineupPersistence store(fixture.directory, fixture.logger,
        [&](const std::filesystem::path& path, std::string_view bytes) -> std::expected<void, host::SnapshotWriteFailure> {
            const auto result = host::AtomicSnapshotFile(path).replace(bytes);
            if (result && flush_failed) {
                return std::unexpected(host::SnapshotWriteFailure{"snapshot directory flush failed after replacement", true});
            }
            return result;
        });
    const auto previous = std::vector{channel(1, 1, terrestrial())};
    const auto refused = store.begin_scan(previous);
    REQUIRE_FALSE(refused);
    CHECK(refused.error() == application::ScanGenerationError::storage_refused);
    CHECK(store.generation() == 1);
    host::FileLineupPersistence reopened(fixture.directory, fixture.logger);
    REQUIRE(reopened.load().size() == 1);
    CHECK(reopened.generation() == 1);
    flush_failed = false;
    REQUIRE((store.begin_scan(previous) == 2));
    CHECK_THAT(fixture.messages.str(), Catch::Matchers::ContainsSubstring("could not be flushed"));
    CHECK(reopened.load().size() == 1);
    CHECK(reopened.generation() == 2);
}

TEST_CASE("A failed writer callback does not terminate a save or reserve an unpublished generation", "[host][lineup][generation]")
{
    SnapshotFixture fixture;
    const auto channels = std::vector{channel(1, 1, terrestrial())};
    REQUIRE((fixture.store.begin_scan(channels) == 1));
    host::FileLineupPersistence broken(fixture.directory, fixture.logger,
        [](const std::filesystem::path&, std::string_view) -> std::expected<void, host::SnapshotWriteFailure> {
            throw 7;
        });
    REQUIRE(broken.load().size() == 1);
    CHECK_FALSE(broken.save(channels));
    const auto reservation = broken.begin_scan(channels);
    REQUIRE_FALSE(reservation);
    CHECK(reservation.error() == application::ScanGenerationError::storage_refused);
    CHECK(broken.generation() == 1);
    REQUIRE(fixture.store.load().size() == 1);
    CHECK(fixture.store.generation() == 1);
}

TEST_CASE("One field outside its contract refuses the whole snapshot and keeps it aside", "[host][persistence][hostile]")
{
    SnapshotFixture fixture;
    const std::vector<std::pair<std::string_view, std::string>> accepted{
        {"the reference entry", valid_entry()},
        {"second generation with the last pipe", altered(R"("generation":1,"plp":null)", R"("generation":2,"plp":255)")},
        {"cable", altered(terrestrial_carrier, R"({"delivery":"cable","frequency":546000000,"symbolRate":6900000})")},
        {"satellite", altered(terrestrial_carrier, R"({"delivery":"satellite","frequency":11700000000,"symbolRate":27500000,"polarisation":"v","generation":1})")},
        {"ATSC", altered(terrestrial_carrier, R"({"delivery":"atsc","frequency":546000000})")},
    };
    for (const auto& [name, entries] : accepted) {
        INFO(name);
        fixture.write(snapshot_of(entries));
        CHECK(fixture.store.load().size() == 1);
        CHECK(fs::exists(fixture.file()));
    }
    REQUIRE(fixture.store.generation() == 3);
    const std::vector<std::pair<std::string_view, std::string>> refused{
        {"zero number", altered(R"("number":1)", R"("number":0)")},
        {"number beyond 32 bits", altered(R"("number":1)", R"("number":4294967296)")},
        {"repeated identity under another number", valid_entry() + "," + altered(R"("number":1)", R"("number":2)")},
        {"network beyond 16 bits", altered(R"("network":12)", R"("network":65536)")},
        {"negative transport", altered(R"("transport":34)", R"("transport":-1)")},
        {"fractional service", altered(R"("service":1)", R"("service":1.5)")},
        {"zero LCN", altered(R"("lcn":1)", R"("lcn":0)")},
        {"LCN beyond ten bits", altered(R"("lcn":1)", R"("lcn":1024)")},
        {"name with an embedded NUL", altered(R"("name":"A")", R"("name":"A\u0000B")")},
        {"name beyond its bound", altered(R"("name":"A")", "\"name\":\"" + std::string(4097, 'n') + "\"")},
        {"name that is no text", altered(R"("name":"A")", R"("name":7)")},
        {"generation zero", altered(R"("generation":1)", R"("generation":0)")},
        {"generation three", altered(R"("generation":1)", R"("generation":3)")},
        {"pipe on the first generation", altered(R"("plp":null)", R"("plp":0)")},
        {"pipe beyond eight bits", altered(R"("generation":1,"plp":null)", R"("generation":2,"plp":256)")},
        {"bandwidth beyond 32 bits", altered(R"("bandwidth":8000000)", R"("bandwidth":4294967296)")},
        {"frequency below every band", altered(R"("frequency":546000000)", R"("frequency":1)")},
        {"unknown delivery", altered(R"("delivery":"terrestrial")", R"("delivery":"radio")")},
        {"cable without a symbol rate", altered(terrestrial_carrier, R"({"delivery":"cable","frequency":546000000,"symbolRate":0})")},
        {"satellite with an unknown polarisation", altered(terrestrial_carrier, R"({"delivery":"satellite","frequency":11700000000,"symbolRate":27500000,"polarisation":"x","generation":1})")},
        {"satellite generation zero", altered(terrestrial_carrier, R"({"delivery":"satellite","frequency":11700000000,"symbolRate":27500000,"polarisation":"v","generation":0})")},
        {"ATSC above every band", altered(terrestrial_carrier, R"({"delivery":"atsc","frequency":12750000001})")},
    };
    for (const auto& [name, entries] : refused) {
        INFO(name);
        fixture.write(snapshot_of(entries));
        CHECK(fixture.store.load().empty());
        CHECK_FALSE(fs::exists(fixture.file()));
    }
    fixture.write(R"({"version":2,"scanGeneration":3,"channels":{}})");
    CHECK(fixture.store.load().empty());
    CHECK_FALSE(fs::exists(fixture.file()));
    fixture.write(snapshot_of(numbered_entries(10001)));
    CHECK(fixture.store.load().empty());
    CHECK_FALSE(fs::exists(fixture.file()));
    fixture.write(snapshot_of(numbered_entries(10000)));
    CHECK(fixture.store.load().size() == 10000);
    CHECK(fixture.store.generation() == 3);
}

TEST_CASE("A line-up that would not restore is refused before it replaces the snapshot", "[host][persistence][hostile]")
{
    SnapshotFixture fixture;
    const auto carrier = terrestrial();
    const std::vector kept{channel(1, 1, carrier)};
    REQUIRE(fixture.store.save(kept));
    const auto bytes = fixture.bytes();
    const auto unmapped = channel(2, 2, nullptr);
    auto elsewhere = channel(2, 2, carrier);
    elsewhere.numbered.service.carrier = application::MultiplexKeyReader().read(
        domain::TerrestrialMultiplex(domain::Frequency::from_hertz(554'000'000).value(), 8'000'000, std::nullopt));
    auto long_name = channel(2, 2, carrier);
    long_name.numbered.service.name.assign(4097, 'n');
    std::vector<application::Channel> crowded;
    for (std::uint32_t at = 1; at <= 10001; ++at) { crowded.push_back(channel(static_cast<std::uint16_t>(at), at, carrier)); }
    for (const auto& refused : {std::vector{unmapped}, std::vector{elsewhere}, std::vector{long_name},
             std::vector{channel(1, 1, carrier), channel(1, 2, carrier)}, std::vector{channel(1, 7, carrier), channel(2, 7, carrier)},
             std::vector{channel(1, 0, carrier)}, crowded}) {
        const auto stored = fixture.store.save(refused);
        REQUIRE_FALSE(stored);
        CHECK(stored.error() == "lineup snapshot could not be prepared or written");
        CHECK(fixture.bytes() == bytes);
    }
    CHECK(fixture.store.load().size() == 1);
    CHECK(fixture.messages.str().empty());
}

TEST_CASE("The kind, provider, flags and every stream of a service survive a restart", "[host][persistence][details]")
{
    SnapshotFixture fixture;
    const auto sent = described_channel();
    REQUIRE(fixture.store.save(std::vector{sent}).has_value());

    host::FileLineupPersistence reopened(fixture.directory, fixture.logger);
    const auto restored = reopened.load();

    REQUIRE(restored.size() == 1);
    const auto& details = restored[0].numbered.service.details;
    CHECK(details.service_type == 0x19);
    CHECK(details.kind == domain::ServiceKind::television);
    CHECK(details.provider == "Rai");
    CHECK(details.scrambled == false);
    CHECK(details.high_definition == true);
    CHECK(details.components.has_value());
    CHECK(lines_of(details) == lines_of(sent.numbered.service.details));
    CHECK(fixture.messages.str().empty());
}

TEST_CASE("A service with nothing known about it restores as nothing known", "[host][persistence][details]")
{
    SnapshotFixture fixture;
    REQUIRE(fixture.store.save(std::vector{channel(1, 1, terrestrial())}).has_value());

    const auto restored = fixture.store.load();

    REQUIRE(restored.size() == 1);
    const auto& details = restored[0].numbered.service.details;
    CHECK_FALSE(details.service_type.has_value());
    CHECK(details.kind == domain::ServiceKind::unclassified);
    CHECK(details.provider.empty());
    CHECK_FALSE(details.scrambled.has_value());
    CHECK_FALSE(details.high_definition.has_value());
    CHECK_FALSE(details.components.has_value());
}

TEST_CASE("Every component a snapshot may name has a reader that restores it", "[host][persistence][details]")
{
    SnapshotFixture fixture;
    const auto sent = described_channel();
    REQUIRE(fixture.store.save(std::vector{sent}).has_value());
    const auto text = fixture.bytes();

    for (const char* kind : {"video", "audio", "subtitle", "teletext"}) {
        CAPTURE(kind);
        CHECK(text.find(std::string("\"kind\":\"") + kind + "\"") != std::string::npos);
    }
    CHECK(text.find("\"streamType\":11") != std::string::npos);
    CHECK(fixture.store.load().size() == 1);
}

TEST_CASE("A snapshot of version two or one restores its services without a description", "[host][persistence][details]")
{
    const std::string entry = R"({"number":1,"network":12,"transport":34,"service":1,"lcn":1,"name":"A","carrier":{"delivery":"terrestrial","frequency":546000000,"bandwidth":8000000,"generation":1,"plp":null}})";
    for (const std::string& document : {R"({"version":2,"scanGeneration":5,"channels":[)" + entry + "]}", R"({"version":1,"channels":[)" + entry + "]}"}) {
        CAPTURE(document.substr(0, 20));
        SnapshotFixture fixture;
        fixture.write(document);

        const auto restored = fixture.store.load();

        REQUIRE(restored.size() == 1);
        CHECK(restored[0].numbered.service.name == "A");
        CHECK(restored[0].numbered.service.details.kind == domain::ServiceKind::unclassified);
        CHECK_FALSE(restored[0].numbered.service.details.components.has_value());
        CHECK(fs::exists(fixture.file()));
    }
}

TEST_CASE("A version three snapshot with one description field outside its contract is refused whole", "[host][persistence][details][hostile]")
{
    SnapshotFixture source;
    REQUIRE(source.store.save(std::vector{described_channel()}).has_value());
    const auto valid = source.bytes();
    REQUIRE(valid.find("\"version\":3") != std::string::npos);
    /// @brief A change of the text of a valid snapshot.
    struct Spoil {
        /// @brief The text to replace.
        const char* from;
        /// @brief The text it becomes.
        const char* to;
    };
    const Spoil spoils[]{
        {"\"details\":", "\"detail\":"},
        {"\"kind\":\"television\"", "\"kind\":\"holovision\""},
        {"\"kind\":\"video\"", "\"kind\":\"hologram\""},
        {"\"codec\":\"h264\"", "\"codec\":\"h265\""},
        {"\"codec\":\"aac\"", "\"codec\":\"vorbis\""},
        {"\"purpose\":\"visual_commentary\"", "\"purpose\":\"loud\""},
        {"\"purpose\":\"subtitles\"", "\"purpose\":\"jokes\""},
        {"\"style\":\"hard_of_hearing\"", "\"style\":\"bold\""},
        {"\"language\":\"ita\"", "\"language\":\"ITA\""},
        {"\"language\":\"ita\"", "\"language\":\"italiano\""},
        {"\"page\":777", "\"page\":99"},
        {"\"page\":777", "\"page\":900"},
        {"\"pid\":257", "\"pid\":8192"},
        {"\"pid\":257", "\"pid\":-1"},
        {"\"serviceType\":25", "\"serviceType\":256"},
        {"\"streamType\":11", "\"streamType\":-1"},
        {"\"scrambled\":false", "\"scrambled\":\"no\""},
        {"\"highDefinition\":true", "\"highDefinition\":1"},
        {"\"components\":[", "\"components\":7,\"x\":["},
        {"\"components\":[", "\"components\":\"none\",\"x\":["},
        {"\"provider\":\"Rai\"", "\"provider\":\"Ra\\u0000i\""},
        {"\"compositionPage\":4", "\"compositionPage\":4.5"},
    };
    for (const auto& spoil : spoils) {
        CAPTURE(spoil.from);
        CAPTURE(spoil.to);
        auto text = valid;
        const auto at = text.find(spoil.from);
        REQUIRE(at != std::string::npos);
        text.replace(at, std::string_view(spoil.from).size(), spoil.to);
        SnapshotFixture fixture;
        fixture.write(text);

        CHECK(fixture.store.load().empty());
        CHECK_FALSE(fs::exists(fixture.file()));
        CHECK(fs::exists(fixture.directory / "lineup.json.rejected"));
    }
}

TEST_CASE("A description with more components than the bound allows is refused whole", "[host][persistence][details][hostile]")
{
    SnapshotFixture source;
    REQUIRE(source.store.save(std::vector{described_channel()}).has_value());
    auto text = source.bytes();
    const auto open = text.find("\"components\":[");
    REQUIRE(open != std::string::npos);
    const auto close = text.find("],\"highDefinition\"", open);
    REQUIRE(close != std::string::npos);
    std::string components;
    for (int at = 0; at < 4097; ++at) { components += std::string(at == 0 ? "" : ",") + R"({"kind":"data","pid":100,"streamType":1})"; }
    text.replace(open + 14, close - open - 14, components);
    SnapshotFixture fixture;
    fixture.write(text);

    CHECK(fixture.store.load().empty());
    CHECK(fs::exists(fixture.directory / "lineup.json.rejected"));
}

TEST_CASE("A description of the most components still restores", "[host][persistence][details]")
{
    SnapshotFixture fixture;
    auto crowded = channel(1, 1, terrestrial());
    auto& crowd = crowded.numbered.service.details.components.emplace();
    for (int at = 0; at < 4096; ++at) { crowd.push_back(std::make_shared<const domain::DataComponent>(static_cast<std::uint16_t>(at), 5)); }
    REQUIRE(fixture.store.save(std::vector{crowded}).has_value());

    const auto restored = fixture.store.load();

    REQUIRE(restored.size() == 1);
    REQUIRE(restored[0].numbered.service.details.components.has_value());
    CHECK(qvn::testing::present(restored[0].numbered.service.details.components).size() == 4096);
}

TEST_CASE("A description with more components than the bound is refused before it replaces the snapshot", "[host][persistence][details]")
{
    SnapshotFixture fixture;
    REQUIRE(fixture.store.save(std::vector{channel(1, 1, terrestrial())}).has_value());
    const auto old = fixture.bytes();
    auto crowded = channel(2, 2, terrestrial());
    auto& crowd = crowded.numbered.service.details.components.emplace();
    for (int at = 0; at < 4097; ++at) { crowd.push_back(std::make_shared<const domain::DataComponent>(1, 5)); }

    const auto refused = fixture.store.save(std::vector{crowded});

    CHECK_FALSE(refused.has_value());
    CHECK(fixture.bytes() == old);
}

TEST_CASE("A description with an absent component is refused before it replaces the snapshot", "[host][persistence][details]")
{
    SnapshotFixture fixture;
    auto broken = channel(1, 1, terrestrial());
    broken.numbered.service.details.components.emplace().push_back(nullptr);

    CHECK_FALSE(fixture.store.save(std::vector{broken}).has_value());
    CHECK_FALSE(fs::exists(fixture.file()));
}

TEST_CASE("A channel name of the longest length restores and one byte more refuses the snapshot whole", "[host][persistence][bounds]")
{
    constexpr std::size_t longest = 4096;
    for (const auto length : {longest, longest + 1}) {
        SnapshotFixture fixture;
        fixture.write(snapshot_of(altered(R"("name":"A")", R"("name":")" + std::string(length, 'n') + R"(")")));

        const auto restored = fixture.store.load();

        CHECK(restored.size() == (length == longest ? 1u : 0u));
        CHECK(fs::exists(fixture.directory / "lineup.json.rejected") == (length != longest));
    }
}

TEST_CASE("A line-up of more channels than the bound is refused before it is written", "[host][persistence][bounds]")
{
    SnapshotFixture fixture;
    std::vector<application::Channel> channels;
    const auto carrier = terrestrial();
    for (std::uint32_t at = 1; at <= 10'001; ++at) { channels.push_back(channel(static_cast<std::uint16_t>(at), at, carrier)); }

    CHECK_FALSE(fixture.store.save(channels).has_value());
    CHECK_FALSE(fs::exists(fixture.file()));
}

TEST_CASE("The limits of the line-up store are the ones its documentation states", "[host][persistence][bounds]")
{
    const host::LineupSnapshotLimits limits;

    CHECK(limits.bytes == 16u * 1024 * 1024);
    CHECK(limits.channels == 10'000);
    CHECK(limits.name == 4096);
    CHECK(limits.components == 4096);
}

TEST_CASE("The number of channels holds at its limit and refuses one more", "[host][persistence][bounds]")
{
    for (const std::uint32_t count : {3u, 4u}) {
        const SnapshotFixture fixture{};
        host::FileLineupPersistence strict(fixture.directory, fixture.logger, {}, small_limits());
        std::vector<application::Channel> channels;
        const auto carrier = terrestrial();
        for (std::uint32_t at = 1; at <= count; ++at) { channels.push_back(channel(static_cast<std::uint16_t>(at), at, carrier)); }

        CHECK(strict.save(channels).has_value() == (count == 3));
        if (count == 3) { CHECK(strict.load().size() == 3); }
    }
}

TEST_CASE("A name and a provider hold at their limit and refuse one more byte", "[host][persistence][bounds]")
{
    for (const std::size_t length : {std::size_t{16}, std::size_t{17}}) {
        const SnapshotFixture fixture{};
        auto named = channel(1, 1, terrestrial());
        named.numbered.service.name = std::string(length, 'n');
        named.numbered.service.details.provider = std::string(length, 'p');
        host::FileLineupPersistence strict(fixture.directory, fixture.logger, {}, small_limits());

        CHECK(strict.save(std::vector{named}).has_value() == (length == 16));
    }
}

TEST_CASE("The streams of a service hold at their limit and refuse one more", "[host][persistence][bounds]")
{
    for (const int count : {2, 3}) {
        const SnapshotFixture fixture{};
        auto crowded = channel(1, 1, terrestrial());
        auto& crowd = crowded.numbered.service.details.components.emplace();
        for (int at = 0; at < count; ++at) { crowd.push_back(std::make_shared<const domain::DataComponent>(static_cast<std::uint16_t>(at), 5)); }
        host::FileLineupPersistence strict(fixture.directory, fixture.logger, {}, small_limits());

        CHECK(strict.save(std::vector{crowded}).has_value() == (count == 2));
    }
}

TEST_CASE("The size of the snapshot holds at its limit and refuses one byte more", "[host][persistence][bounds]")
{
    SnapshotFixture fixture;
    const std::vector channels{channel(1, 1, terrestrial())};
    REQUIRE(fixture.store.save(channels).has_value());
    const auto size = static_cast<std::size_t>(fs::file_size(fixture.file()));
    auto exact = small_limits();
    exact.bytes = size;
    auto short_by_one = small_limits();
    short_by_one.bytes = size - 1;

    host::FileLineupPersistence holds(fixture.directory, fixture.logger, {}, exact);
    host::FileLineupPersistence refuses(fixture.directory, fixture.logger, {}, short_by_one);

    CHECK(holds.load().size() == 1);
    CHECK_FALSE(refuses.save(channels).has_value());
    CHECK(refuses.load().empty());
}

TEST_CASE("A service name that is not UTF-8 does not refuse the save", "[host][persistence]")
{
    SnapshotFixture fixture;
    auto broken = channel(1, 1, terrestrial());
    broken.numbered.service.name = "Canale \xFF";
    const std::vector<application::Channel> channels{broken, channel(2, 2, terrestrial())};

    REQUIRE(fixture.store.save(channels).has_value());
    const auto restored = fixture.store.load();

    REQUIRE(restored.size() == 2);
    CHECK(restored[0].numbered.service.name == "Canale \xEF\xBF\xBD");
    CHECK(restored[1].numbered.service.name == channels[1].numbered.service.name);
}