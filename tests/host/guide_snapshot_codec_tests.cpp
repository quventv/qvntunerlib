#include <chrono>
#include <cstdint>
#include <format>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <spdlog/logger.h>

#include "../support/present.hpp"
#include "host/guide_snapshot_codec.hpp"

using namespace qvn;
using namespace std::chrono_literals;

namespace {

/// @brief The instant the events are placed at.
constexpr std::chrono::sys_seconds noon = std::chrono::sys_days(std::chrono::year(2026) / 12 / 7) + 12h;

/// @brief Makes an event.
/// @param id The identifier.
/// @return The event.
application::GuideEvent event(std::uint16_t id)
{
    return application::GuideEvent{8572, 203, domain::ServiceId(1551), id, noon, 30min, "Titolo", "Breve"};
}

/// @brief Holds a codec over the limits of the host and the log it writes causes to.
struct Rig {
    /// @brief The limits of the codec.
    host::GuideSnapshotLimits limits;
    /// @brief The codec.
    host::GuideSnapshotCodec codec{limits};
    /// @brief The log the causes are written to.
    host::SnapshotLog log{std::make_shared<spdlog::logger>("codec"), "Guide"};
};

} // namespace

TEST_CASE("The text a codec writes is read back as the events it was made of", "[host][guide][codec]")
{
    Rig rig;
    const std::vector events{event(1), event(2)};

    const auto text = rig.codec.written(events, noon);
    const auto read = rig.codec.restored(text, rig.log);

    const auto& restored = qvn::testing::present(read);
    REQUIRE(restored.size() == 2);
    CHECK(restored[0].title == "Titolo");
    CHECK(restored[1].event == 2);
}

TEST_CASE("Text that is not a snapshot is refused whole, whatever it holds", "[host][guide][codec]")
{
    Rig rig;

    CHECK_FALSE(rig.codec.restored("", rig.log).has_value());
    CHECK_FALSE(rig.codec.restored("not json", rig.log).has_value());
    CHECK_FALSE(rig.codec.restored(R"({"version":2,"savedAt":0,"events":[]})", rig.log).has_value());
    CHECK_FALSE(rig.codec.restored(R"({"version":1,"savedAt":0,"events":[{"title":"x"}]})", rig.log).has_value());
}

TEST_CASE("A codec writes no more events than its limits allow", "[host][guide][codec]")
{
    Rig rig;
    rig.limits.events = 1;
    const std::vector events{event(1), event(2)};

    CHECK_THROWS_AS(rig.codec.written(events, noon), std::invalid_argument);
}

TEST_CASE("The text of a snapshot keeps the order of keys a JSON object dumps", "[host][guide][codec]")
{
    const Rig rig;
    const std::vector events{event(1)};

    const auto text = rig.codec.written(events, noon);

    CHECK(text.starts_with(R"({"events":[{"description":"Breve","details":{"components":[],"content":[],"extendedDescription":"","ratings":[]},"event":1,)"));
    CHECK(text.ends_with(std::format(R"(],"savedAt":{},"version":1}})", noon.time_since_epoch().count())));
}

TEST_CASE("A snapshot stops growing once it passes the limit of bytes, and is then refused", "[host][guide][codec]")
{
    Rig rig;
    rig.limits.bytes = 300;
    const std::vector events{event(1), event(2), event(3), event(4), event(5), event(6), event(7), event(8), event(9), event(10)};

    const auto text = rig.codec.written(events, noon);

    CHECK(text.size() > rig.limits.bytes);
    CHECK(text.size() < 3 * rig.limits.bytes);
    CHECK_FALSE(rig.codec.restored(text, rig.log).has_value());
}

TEST_CASE("A snapshot read from its text releases the text before the events are built", "[host][guide][codec]")
{
    Rig rig;
    std::string text = rig.codec.written(std::vector{event(1)}, noon);

    const auto read = rig.codec.restored(std::move(text), rig.log);

    CHECK(qvn::testing::present(read).size() == 1);
}

TEST_CASE("A store full of heavy events writes a snapshot that fits the file, whole", "[host][guide][codec][bounds]")
{
    const Rig rig;
    auto heavy = event(1);
    heavy.title = std::string(60, 't');
    heavy.description = std::string(160, 'd');
    heavy.details.extended_description = std::string(400, 'e');
    heavy.details.content = {{1, 2, 3}, {10, 0, 255}};
    heavy.details.ratings = {{*domain::CountryCode::from("ITA"), 14}};
    heavy.details.components = {{5, 1, 2, *domain::LanguageCode::from("ita")}, {5, 1, 3, *domain::LanguageCode::from("eng")}};
    const std::vector<application::GuideEvent> events(application::guide_event_capacity, heavy);

    const auto text = rig.codec.written(events, noon);

    CHECK(text.size() <= rig.limits.bytes);
    CHECK(text.ends_with(R"(,"version":1})"));
    CHECK(rig.limits.events == application::guide_event_capacity);
}

TEST_CASE("An event with every field and quoted text is read back equal", "[host][guide][codec]")
{
    Rig rig;
    auto full = event(7);
    full.title = "Il \"titolo\" \\ con\ttab";
    full.description = "Breve\nsu due righe";
    full.details.extended_description = std::string(300, 'e') + " accentata: \xC3\xA0";
    full.details.content = {{1, 2, 3}, {10, 0, 255}};
    full.details.ratings = {{*domain::CountryCode::from("ITA"), 14}, {*domain::CountryCode::from("FRA"), 0}};
    full.details.components = {{5, 1, 2, *domain::LanguageCode::from("ita")}};
    const std::vector events{full, event(8)};

    const auto read = rig.codec.restored(rig.codec.written(events, noon), rig.log);

    CHECK(qvn::testing::present(read) == events);
}

TEST_CASE("Events are read one at a time, and a list that holds anything else is refused", "[host][guide][codec]")
{
    Rig rig;

    CHECK_FALSE(rig.codec.restored(R"({"version":1,"savedAt":0,"events":[1]})", rig.log).has_value());
    CHECK_FALSE(rig.codec.restored(R"({"version":1,"savedAt":0,"events":{"a":{}}})", rig.log).has_value());
    CHECK_FALSE(rig.codec.restored(R"({"version":1,"savedAt":0})", rig.log).has_value());
    CHECK(rig.codec.restored(R"({"version":1,"savedAt":0,"events":[]})", rig.log).has_value());
}

TEST_CASE("A snapshot with more events than the limit of the reader is refused", "[host][guide][codec]")
{
    const Rig writer;
    Rig reader;
    reader.limits.events = 1;
    const std::vector events{event(1), event(2)};

    CHECK_FALSE(reader.codec.restored(writer.codec.written(events, noon), reader.log).has_value());
    reader.limits.events = 2;
    CHECK(reader.codec.restored(writer.codec.written(events, noon), reader.log).has_value());
}

TEST_CASE("A snapshot of a version this reader does not know is refused after its events were read", "[host][guide][codec]")
{
    Rig rig;
    const std::vector events{event(1)};
    auto text = rig.codec.written(events, noon);
    const auto at = text.rfind(R"("version":1)");
    REQUIRE(at != std::string::npos);
    text.replace(at, 11, R"("version":2)");

    CHECK_FALSE(rig.codec.restored(text, rig.log).has_value());
}

TEST_CASE("An object that stands anywhere but in the list of events is not an event, though it looks like one", "[host][guide][codec]")
{
    Rig rig;
    const auto written = rig.codec.written(std::vector{event(1)}, noon);
    const auto first = written.find('[') + 1;
    const auto last = written.find("],\"savedAt\"");
    const auto entry = written.substr(first, last - first);

    CHECK(rig.codec.restored(R"({"events":[],"savedAt":0,"version":1})", rig.log).has_value());
    CHECK_FALSE(rig.codec.restored(R"({"events":[],"extra":{"a":)" + entry + R"(},"savedAt":0,"version":1})", rig.log).has_value());
    CHECK_FALSE(rig.codec.restored(R"({"events":[],"extra":[)" + entry + R"(],"savedAt":0,"version":1})", rig.log).has_value());
    CHECK(rig.codec.restored(R"({"events":[)" + entry + R"(],"savedAt":0,"version":1})", rig.log).has_value());
}

TEST_CASE("The counted form says how many events the text left out for the limit of bytes", "[host][guide][codec][bounds]")
{
    Rig rig;
    const std::vector events{event(1), event(2), event(3)};

    const auto whole = rig.codec.counted(events, noon);
    CHECK(whole.omitted == 0);
    CHECK(whole.text == rig.codec.written(events, noon));

    rig.limits.bytes = 100;
    const auto cut = rig.codec.counted(events, noon);
    CHECK(cut.omitted == 2);
    CHECK(cut.text.size() > rig.limits.bytes);
    CHECK(cut.text == rig.codec.written(events, noon));
}

TEST_CASE("The CRIDs and the running status of an event are kept, and an event without them is written as it was", "[host][guide][codec][crid]")
{
    Rig rig;
    auto described = event(7);
    described.details.series_crid = "crid://example.org/series-7";
    described.details.episode_crid = "crid://example.org/series-7/3 \"quoted\"";
    described.details.running_status = domain::RunningStatus::starts_soon;
    auto status_only = event(8);
    status_only.details.running_status = domain::RunningStatus::off_air;
    const auto plain = event(9);
    const std::vector events{described, status_only, plain};

    const auto text = rig.codec.written(events, noon);
    const auto read = rig.codec.restored(text, rig.log);

    CHECK(qvn::testing::present(read) == events);
    const auto only_plain = rig.codec.written(std::vector{plain}, noon);
    CHECK(only_plain.find("Crid") == std::string::npos);
    CHECK(only_plain.find("runningStatus") == std::string::npos);
}

TEST_CASE("A snapshot of an earlier version holds no CRID and reads with none, and a running status outside the six refuses it", "[host][guide][codec][crid]")
{
    Rig rig;
    const auto text = rig.codec.written(std::vector{event(1)}, noon);
    CHECK(qvn::testing::present(rig.codec.restored(text, rig.log)).front().details.series_crid.empty());

    auto broken = rig.codec.written(std::vector{event(1)}, noon);
    const auto at = broken.find("\"components\":[]");
    REQUIRE(at != std::string::npos);
    broken.insert(at, "\"runningStatus\":6,");
    CHECK_FALSE(rig.codec.restored(broken, rig.log).has_value());
}
