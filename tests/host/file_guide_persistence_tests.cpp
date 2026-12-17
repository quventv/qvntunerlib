#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <spdlog/logger.h>
#include <spdlog/sinks/ostream_sink.h>

#include "../support/present.hpp"
#include "../support/scratch_path.hpp"
#include "host/file_guide_persistence.hpp"
#include "host/snapshot_files.hpp"

namespace {

using namespace qvn;
using namespace std::chrono_literals;
namespace fs = std::filesystem;
using application::GuideEvent;
using domain::ServiceId;

/// @brief The instant the events are placed around.
constexpr std::chrono::sys_seconds noon = std::chrono::sys_days(std::chrono::year(2026) / 12 / 7) + 12h;

/// @brief A store over a folder of its own, a log it keeps and the file it writes.
class Fixture final {
public:
    /// @brief Makes the folder and opens the store.
    Fixture() : directory(qvn::testing::ScratchPath("qvn-guide").path()),
        logger(std::make_shared<spdlog::logger>("fixture", std::make_shared<spdlog::sinks::ostream_sink_mt>(messages))), store(directory, logger)
    {
        logger->set_level(spdlog::level::trace);
        if (!fs::create_directory(directory)) { throw std::runtime_error("cannot create guide fixture directory"); }
    }
    /// @brief Removes the folder.
    ~Fixture()
    {
        std::error_code ignored;
        fs::permissions(directory, fs::perms::owner_all, fs::perm_options::add, ignored);
        fs::remove_all(directory, ignored);
    }
    /// @brief Gets the snapshot file.
    /// @return The path.
    [[nodiscard]] fs::path file() const { return directory / "guide.json"; }
    /// @brief Writes the snapshot file.
    /// @param text The bytes.
    void write(const std::string& text) const { std::ofstream(file(), std::ios::binary) << text; }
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
    host::FileGuidePersistence store;
};

/// @brief Makes an event.
/// @param id The identifier.
/// @param title The title.
/// @return The event.
GuideEvent event(std::uint16_t id, std::string title = "Titolo")
{
    return GuideEvent{8572, 203, ServiceId(1551), id, noon + 1h, 30min, std::move(title), "Breve"};
}

/// @brief Makes an event with every detail.
/// @return The event.
GuideEvent detailed()
{
    auto described = event(7);
    described.details.extended_description = "Il testo lungo";
    described.details.content = {{1, 3, 0}, {10, 0, 255}};
    described.details.ratings = {{"ITA", 5}, {"DEU", 15}};
    described.details.components = {{5, 0x0B, 3, "ita"}, {2, 3, 4, ""}};
    return described;
}

/// @brief Gives small limits, so that each bound is proved at its exact value without a large file.
/// @return The limits.
host::GuideSnapshotLimits small_limits()
{
    host::GuideSnapshotLimits limits;
    limits.bytes = std::size_t{1024} * 1024;
    limits.events = 4;
    limits.text = 64;
    limits.entries = 3;
    return limits;
}

} // namespace

TEST_CASE("Events and everything they carry survive a restart", "[host][guide][persistence]")
{
    Fixture fixture;
    const std::vector events{event(1, "Telegiornale"), detailed()};
    REQUIRE(fixture.store.save(events, noon).has_value());

    host::FileGuidePersistence reopened(fixture.directory, fixture.logger);
    const auto restored = reopened.load();

    REQUIRE(restored.size() == 2);
    CHECK(restored[0].title == "Telegiornale");
    CHECK(restored[0].description == "Breve");
    CHECK(restored[0].starts == noon + 1h);
    CHECK(restored[0].lasts == 30min);
    CHECK(restored[0].original_network == 8572);
    CHECK(restored[0].transport_stream == 203);
    CHECK(restored[0].service.value() == 1551);
    CHECK(restored[0].details.empty());
    CHECK(restored[1].event == 7);
    CHECK(restored[1].details.extended_description == "Il testo lungo");
    CHECK((restored[1].details.content == detailed().details.content));
    CHECK((restored[1].details.ratings == detailed().details.ratings));
    CHECK((restored[1].details.components == detailed().details.components));
}

TEST_CASE("A missing snapshot is an empty guide with no warning", "[host][guide][persistence]")
{
    Fixture fixture;

    CHECK(fixture.store.load().empty());
    CHECK(fixture.messages.str().find("warning") == std::string::npos);
}

TEST_CASE("Saving no event writes an empty guide that reads back as none", "[host][guide][persistence]")
{
    Fixture fixture;

    REQUIRE(fixture.store.save({}, noon).has_value());

    CHECK(fs::exists(fixture.file()));
    CHECK(fixture.store.load().empty());
    CHECK(fs::exists(fixture.file()));
}

TEST_CASE("A snapshot that is malformed or of another version is kept aside and the guide starts empty", "[host][guide][persistence]")
{
    for (const char* text : {R"({"version":1,"savedAt":0,"events":[)", R"({"version":2,"savedAt":0,"events":[]})", R"({"version":1,"events":[]})",
             R"({"version":1,"savedAt":0,"events":{}})", "[]", ""}) {
        CAPTURE(text);
        Fixture fixture;
        fixture.write(text);

        CHECK(fixture.store.load().empty());

        CHECK_FALSE(fs::exists(fixture.file()));
        CHECK(fs::exists(fixture.directory / "guide.json.rejected"));
        CHECK(fixture.messages.str().find("malformed or unsupported; kept aside") != std::string::npos);
    }
}

TEST_CASE("One field outside its contract refuses the whole snapshot", "[host][guide][persistence][hostile]")
{
    Fixture source;
    REQUIRE(source.store.save(std::vector{detailed()}, noon).has_value());
    const auto valid = source.bytes();
    /// @brief A change of the text of a valid snapshot.
    struct Spoil {
        /// @brief The text to replace.
        const char* from;
        /// @brief The text it becomes.
        const char* to;
    };
    const Spoil spoils[]{
        {"\"lasts\":1800", "\"lasts\":0"},
        {"\"lasts\":1800", "\"lasts\":-5"},
        {"\"lasts\":1800", "\"lasts\":1.5"},
        {"\"network\":8572", "\"network\":65536"},
        {"\"event\":7", "\"event\":-1"},
        {"\"title\":\"Titolo\"", "\"title\":7"},
        {"\"title\":\"Titolo\"", "\"title\":\"Ti\\u0000tolo\""},
        {"\"country\":\"ITA\"", "\"country\":\"ita\""},
        {"\"country\":\"ITA\"", "\"country\":\"IT\""},
        {"\"language\":\"ita\"", "\"language\":\"ITA\""},
        {"\"streamContent\":5", "\"streamContent\":16"},
        {"\"rating\":5", "\"rating\":256"},
        {"\"content\":[[1,3,0]", "\"content\":[[1,3]"},
        {"\"content\":[[1,3,0]", "\"content\":[[16,3,0]"},
        {"\"details\":", "\"detail\":"},
        {"\"savedAt\":", "\"saved\":"},
    };
    for (const auto& spoil : spoils) {
        CAPTURE(spoil.from);
        CAPTURE(spoil.to);
        auto text = valid;
        const auto at = text.find(spoil.from);
        REQUIRE(at != std::string::npos);
        text.replace(at, std::string_view(spoil.from).size(), spoil.to);
        Fixture fixture;
        fixture.write(text);

        CHECK(fixture.store.load().empty());
        CHECK(fs::exists(fixture.directory / "guide.json.rejected"));
    }
}

TEST_CASE("A snapshot with a repeated key, deep nesting or too many bytes is refused", "[host][guide][persistence][hostile]")
{
    for (const std::string& text : {std::string(R"({"version":1,"version":1,"savedAt":0,"events":[]})"), std::string(40, '[') + std::string(40, ']'),
             std::string(64 * 1024 * 1024 + 1, ' ')}) {
        Fixture fixture;
        fixture.write(text);

        CHECK(fixture.store.load().empty());
        CHECK(fs::exists(fixture.directory / "guide.json.rejected"));
    }
}

TEST_CASE("Text that is not UTF-8 is written with the replacement character and the snapshot still reads", "[host][guide][persistence]")
{
    Fixture fixture;
    REQUIRE(fixture.store.save(std::vector{event(1, "Caff\xE8 Italia")}, noon).has_value());

    const auto restored = fixture.store.load();

    REQUIRE(restored.size() == 1);
    CHECK(restored[0].title == "Caff\xEF\xBF\xBD Italia");
}

TEST_CASE("A refused write names its reason, leaves the earlier snapshot and warns once", "[host][guide][persistence]")
{
    Fixture fixture;
    REQUIRE(fixture.store.save(std::vector{event(1)}, noon).has_value());
    const auto before = fixture.bytes();
    host::FileGuidePersistence refusing(fixture.directory, fixture.logger,
        [](const fs::path&, std::string_view) -> std::expected<void, host::SnapshotWriteFailure> { return std::unexpected(host::SnapshotWriteFailure{"fixture refusal", false}); });

    const auto first = refusing.save(std::vector{event(2)}, noon);
    const auto second = refusing.save(std::vector{event(3)}, noon);

    REQUIRE_FALSE(first.has_value());
    CHECK(first.error() == application::GuideSaveFailure::not_written);
    CHECK_FALSE(second.has_value());
    CHECK(fixture.bytes() == before);
    const auto log = fixture.messages.str();
    const auto at = log.find("could not be written");
    REQUIRE(at != std::string::npos);
    CHECK(log.find("could not be written", at + 1) == std::string::npos);
}

TEST_CASE("A write whose replacement took effect but could not be flushed says so", "[host][guide][persistence]")
{
    const Fixture fixture{};
    host::FileGuidePersistence flushing(fixture.directory, fixture.logger,
        [](const fs::path&, std::string_view) -> std::expected<void, host::SnapshotWriteFailure> { return std::unexpected(host::SnapshotWriteFailure{"fixture flush", true}); });

    CHECK_FALSE(flushing.save(std::vector{event(1)}, noon).has_value());

    CHECK(fixture.messages.str().find("was replaced, but could not be flushed") != std::string::npos);
}

TEST_CASE("A writer that throws leaves a named refusal and no exception", "[host][guide][persistence]")
{
    const Fixture fixture{};
    host::FileGuidePersistence throwing(fixture.directory, fixture.logger,
        [](const fs::path&, std::string_view) -> std::expected<void, host::SnapshotWriteFailure> { throw std::runtime_error("fixture failure"); });

    const auto refused = throwing.save(std::vector{event(1)}, noon);

    REQUIRE_FALSE(refused.has_value());
    CHECK(refused.error() == application::GuideSaveFailure::not_prepared);
}

TEST_CASE("The log never names a path or a programme", "[host][guide][persistence]")
{
    Fixture fixture;
    fixture.write(R"({"version":1,"savedAt":0,"events":[{"title":"Segreto"}]})");

    static_cast<void>(fixture.store.load());

    const auto log = fixture.messages.str();
    CHECK(log.find("Segreto") == std::string::npos);
    CHECK(log.find(fixture.directory.string()) == std::string::npos);
}

TEST_CASE("The store needs a logger", "[host][guide][persistence]")
{
    CHECK_THROWS_AS(host::FileGuidePersistence(fs::temp_directory_path(), nullptr), std::invalid_argument);
}

TEST_CASE("A snapshot file is read whole, or says why not", "[host][guide][persistence][files]")
{
    const Fixture fixture{};
    const host::SnapshotFiles files;
    fixture.write("abcdef");

    const auto whole = files.read(fixture.file(), 100);
    const auto cut = files.read(fixture.file(), 3);
    const auto absent = files.read(fixture.directory / "absent.json", 100);
    const auto directory = files.read(fixture.directory, 100);

    REQUIRE(whole);
    CHECK(qvn::testing::present(whole.value()) == "abcdef");
    REQUIRE(cut);
    CHECK(qvn::testing::present(cut.value()).size() == 4);
    REQUIRE(absent);
    CHECK_FALSE(absent->has_value());
    REQUIRE_FALSE(directory);
    CHECK(directory.error() == host::SnapshotReadFailure::not_regular);
}

TEST_CASE("A refused snapshot is renamed with a growing suffix and a missing one is not", "[host][guide][persistence][files]")
{
    const Fixture fixture{};
    const host::SnapshotFiles files;

    CHECK_FALSE(files.set_aside(fixture.file()));
    fixture.write("one");
    CHECK(files.set_aside(fixture.file()));
    fixture.write("two");
    CHECK(files.set_aside(fixture.file()));

    CHECK(fs::exists(fixture.directory / "guide.json.rejected"));
    CHECK(fs::exists(fixture.directory / "guide.json.rejected.1"));
    CHECK_FALSE(fs::exists(fixture.file()));
}

TEST_CASE("Every read failure has words for the log", "[host][guide][persistence][files]")
{
    using host::SnapshotReadFailure;
    CHECK(code_of(SnapshotReadFailure::inspect) == "cannot be inspected");
    CHECK(code_of(SnapshotReadFailure::not_regular) == "is not a readable regular file");
    CHECK(code_of(SnapshotReadFailure::open) == "cannot be opened");
    CHECK(code_of(SnapshotReadFailure::read) == "cannot be read");
}

TEST_CASE("The lists of an event hold the most entries and one more refuses the snapshot whole", "[host][guide][persistence][bounds]")
{
    constexpr std::size_t most = 256;
    for (const auto count : {most, most + 1}) {
        Fixture fixture;
        auto described = event(1);
        described.details.content.assign(count, {1, 3, 0});
        REQUIRE(fixture.store.save(std::vector{described}, noon).has_value());

        host::FileGuidePersistence reopened(fixture.directory, fixture.logger);

        CHECK(reopened.load().size() == (count == most ? 1u : 0u));
    }
}

TEST_CASE("A text of the longest length restores and one byte more refuses the snapshot whole", "[host][guide][persistence][bounds]")
{
    constexpr std::size_t longest = 65'536;
    for (const auto length : {longest, longest + 1}) {
        Fixture fixture;
        REQUIRE(fixture.store.save(std::vector{event(1, std::string(length, 't'))}, noon).has_value());

        host::FileGuidePersistence reopened(fixture.directory, fixture.logger);

        CHECK(reopened.load().size() == (length == longest ? 1u : 0u));
    }
}

TEST_CASE("More events than the bound are refused before anything is written", "[host][guide][persistence][bounds]")
{
    Fixture fixture;
    const std::vector<GuideEvent> many(application::guide_event_capacity + 1, event(1));

    const auto saved = fixture.store.save(many, noon);

    REQUIRE_FALSE(saved.has_value());
    CHECK(saved.error() == application::GuideSaveFailure::too_large);
    CHECK_FALSE(fs::exists(fixture.file()));
}

TEST_CASE("The limits of the host are the ones its documentation states", "[host][guide][persistence][bounds]")
{
    const host::GuideSnapshotLimits limits;

    CHECK(limits.bytes == 64u * 1024 * 1024);
    CHECK(limits.events == application::guide_event_capacity);
    CHECK(limits.text == 65'536);
    CHECK(limits.entries == 256);
}

TEST_CASE("The number of events holds at its limit and refuses one more, on saving and on loading", "[host][guide][persistence][bounds]")
{
    for (const std::size_t count : {std::size_t{4}, std::size_t{5}}) {
        Fixture fixture;
        host::FileGuidePersistence strict(fixture.directory, fixture.logger, {}, small_limits());
        std::vector<GuideEvent> events;
        events.reserve(count);
        for (std::size_t at = 0; at < count; ++at) { events.push_back(event(static_cast<std::uint16_t>(at))); }

        const auto saved = strict.save(events, noon);

        CHECK(saved.has_value() == (count == 4));
        REQUIRE(fixture.store.save(events, noon).has_value());
        CHECK(strict.load().size() == (count == 4 ? 4u : 0u));
    }
}

TEST_CASE("A text holds at its limit and refuses one more byte", "[host][guide][persistence][bounds]")
{
    for (const std::size_t length : {std::size_t{64}, std::size_t{65}}) {
        Fixture fixture;
        REQUIRE(fixture.store.save(std::vector{event(1, std::string(length, 't'))}, noon).has_value());
        host::FileGuidePersistence strict(fixture.directory, fixture.logger, {}, small_limits());

        CHECK(strict.load().size() == (length == 64 ? 1u : 0u));
    }
}

TEST_CASE("The entries of one event hold at their limit and refuse one more", "[host][guide][persistence][bounds]")
{
    for (const std::size_t count : {std::size_t{3}, std::size_t{4}}) {
        Fixture fixture;
        auto described = event(1);
        described.details.ratings.assign(count, {"ITA", 5});
        REQUIRE(fixture.store.save(std::vector{described}, noon).has_value());
        host::FileGuidePersistence strict(fixture.directory, fixture.logger, {}, small_limits());

        CHECK(strict.load().size() == (count == 3 ? 1u : 0u));
    }
}

TEST_CASE("The size of the snapshot holds at its limit and refuses one byte more, on loading and on saving", "[host][guide][persistence][bounds]")
{
    Fixture fixture;
    const std::vector events{event(1, "Titolo")};
    REQUIRE(fixture.store.save(events, noon).has_value());
    const auto size = static_cast<std::size_t>(fs::file_size(fixture.file()));
    auto exact = small_limits();
    exact.bytes = size;
    auto short_by_one = small_limits();
    short_by_one.bytes = size - 1;

    host::FileGuidePersistence holds(fixture.directory, fixture.logger, {}, exact);
    host::FileGuidePersistence refuses(fixture.directory, fixture.logger, {}, short_by_one);

    CHECK(holds.load().size() == 1);
    CHECK(refuses.save(events, noon).error() == application::GuideSaveFailure::too_large);
    CHECK(refuses.load().empty());
}

TEST_CASE("A snapshot above the limit of bytes is refused with a warning and the number of events it left out", "[host][guide][persistence][bounds]")
{
    const Fixture fixture;
    auto narrow = small_limits();
    narrow.bytes = 300;
    host::FileGuidePersistence strict(fixture.directory, fixture.logger, {}, narrow);
    const std::vector<GuideEvent> events{event(1, std::string(200, 't')), event(2, std::string(200, 't')), event(3, std::string(200, 't'))};

    const auto saved = strict.save(events, noon);

    REQUIRE_FALSE(saved.has_value());
    CHECK(saved.error() == application::GuideSaveFailure::too_large);
    CHECK(fixture.messages.str().find("is above its limit of bytes and was not written") != std::string::npos);
    CHECK(fixture.messages.str().find("2 of 3 events did not fit the limit of bytes") != std::string::npos);
    CHECK_FALSE(fs::exists(fixture.file()));
}

TEST_CASE("The folder of the snapshot is made when the first snapshot is written, not before", "[host][guide][persistence]")
{
    const qvn::testing::ScratchPath folder("qvn-guide-lazy");
    host::FileGuidePersistence store(folder.path(), std::make_shared<spdlog::logger>("lazy"));
    const std::vector<GuideEvent> events{event(1)};

    CHECK_FALSE(fs::exists(folder.path()));
    REQUIRE(store.save(events, noon).has_value());

    CHECK(fs::exists(folder.path() / "guide.json"));
    std::error_code ignored;
    fs::remove_all(folder.path(), ignored);
}

TEST_CASE("A small snapshot is read into a buffer of its own size, not the size of the limit", "[host][guide][persistence]")
{
    const qvn::testing::ScratchPath file("qvn-guide-small", ".json");
    std::ofstream(file.path(), std::ios::binary) << "{}";

    const auto read = host::SnapshotFiles().read(file.path(), std::size_t{64} * 1024 * 1024);

    REQUIRE(read.has_value());
    const auto& contents = qvn::testing::present(*read);
    CHECK(contents == "{}");
    CHECK(contents.capacity() < 4096);
    std::error_code ignored;
    fs::remove(file.path(), ignored);
}
