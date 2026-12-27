#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "../support/present.hpp"
#include "../support/recording_diagnostics.hpp"
#include "../support/recording_telemetry.hpp"
#include "../support/settable_lineup.hpp"
#include "application/guide_now.hpp"
#include "application/guide_store.hpp"
#include "application/guide_window.hpp"
#include "application/lineup_guide.hpp"

using namespace qvn::application;
using namespace std::chrono_literals;
using Catch::Matchers::ContainsSubstring;
using qvn::domain::ServiceId;

namespace {

/// @brief The instant the cases are set at.
constexpr std::chrono::sys_seconds noon = std::chrono::sys_days(std::chrono::year(2026) / 12 / 7) + 12h;

/// @brief Makes an event.
/// @param service The service identifier.
/// @param id The event identifier.
/// @param starts The start.
/// @param lasts The length.
/// @param title The title.
/// @return The event.
GuideEvent event(std::uint16_t service, std::uint16_t id, std::chrono::sys_seconds starts, std::chrono::seconds lasts, std::string title = "t")
{
    return GuideEvent{8572, 203, ServiceId(service), id, starts, lasts, std::move(title), {}};
}

} // namespace

TEST_CASE("A schedule announced again under new identifiers displaces the one no longer announced", "[application][guide][store]")
{
    qvn::testing::RecordingTelemetry telemetry;
    GuideStore store(8, telemetry);
    REQUIRE(store.put(event(1, 10, noon + 1h, 30min, "old first"), noon) == GuidePutResult::stored);
    REQUIRE(store.put(event(1, 11, noon + 90min, 30min, "old second"), noon) == GuidePutResult::stored);
    REQUIRE(store.put(event(2, 12, noon + 1h, 30min, "another service"), noon) == GuidePutResult::stored);

    REQUIRE(store.put(event(1, 20, noon + 65min, 30min, "new first"), noon + 10min) == GuidePutResult::stored);

    const auto between = store.events();
    REQUIRE(between.size() == 3);
    CHECK(between[0].title == "old second");
    CHECK(between[1].title == "new first");
    CHECK(between[2].title == "another service");

    REQUIRE(store.put(event(1, 21, noon + 95min, 30min, "new second"), noon + 10min) == GuidePutResult::stored);

    const auto after = store.events();
    REQUIRE(after.size() == 3);
    CHECK(after[0].title == "new first");
    CHECK(after[1].title == "new second");
}

TEST_CASE("Events a carrier still announces are kept, however they overlap", "[application][guide][store]")
{
    qvn::testing::RecordingTelemetry telemetry;
    GuideStore store(8, telemetry);

    for (auto at = noon; at <= noon + 10min; at += 30s) {
        REQUIRE(store.put(event(1, 10, noon + 1h, 30min), at) == GuidePutResult::stored);
        REQUIRE(store.put(event(1, 11, noon + 1h, 40min), at) == GuidePutResult::stored);
    }

    CHECK(store.size() == 2);
    CHECK(store.revision() == 2);
}

TEST_CASE("An event repeated unchanged displaces one that has fallen silent, and says that the guide changed", "[application][guide][store]")
{
    qvn::testing::RecordingTelemetry telemetry;
    GuideStore store(8, telemetry);
    REQUIRE(store.put(event(1, 10, noon + 1h, 30min, "silent"), noon) == GuidePutResult::stored);
    REQUIRE(store.put(event(1, 11, noon + 1h, 30min, "announced"), noon) == GuidePutResult::stored);
    REQUIRE(store.put(event(1, 11, noon + 1h, 30min, "announced"), noon + GuideStore::silence_before_displacement) == GuidePutResult::stored);
    REQUIRE(store.size() == 2);

    REQUIRE(store.put(event(1, 11, noon + 1h, 30min, "announced"), noon + GuideStore::silence_before_displacement + 1s) == GuidePutResult::stored);

    const auto kept = store.events();
    REQUIRE(kept.size() == 1);
    CHECK(kept[0].title == "announced");
    CHECK(store.revision() == 3);
}

TEST_CASE("An event announced again replaces the one kept, even in a full store", "[application][guide][store]")
{
    qvn::testing::RecordingTelemetry telemetry;
    GuideStore store(1, telemetry);

    REQUIRE(store.put(event(1, 7, noon, 1h, "first"), noon) == GuidePutResult::stored);
    REQUIRE(store.put(event(1, 7, noon, 2h, "second"), noon) == GuidePutResult::stored);

    const auto kept = store.events();
    REQUIRE(kept.size() == 1);
    CHECK(kept[0].title == "second");
    CHECK(kept[0].lasts == 2h);
}

TEST_CASE("An event that ended, ends now or has no length is not kept", "[application][guide][store]")
{
    qvn::testing::RecordingTelemetry telemetry;
    GuideStore store(8, telemetry);

    CHECK(store.put(event(1, 1, noon - 2h, 1h), noon) == GuidePutResult::expired);
    CHECK(store.put(event(1, 2, noon - 1h, 1h), noon) == GuidePutResult::expired);
    CHECK(store.put(event(1, 3, noon, 0s), noon) == GuidePutResult::invalid);
    CHECK(store.put(event(1, 4, noon + 1h, -1s), noon) == GuidePutResult::invalid);
    CHECK(store.put(event(1, 5, noon - 1h, 1h + 1s), noon) == GuidePutResult::stored);
    CHECK(store.size() == 1);
}

TEST_CASE("A full store makes room from what ended and refuses when nothing has", "[application][guide][store]")
{
    qvn::testing::RecordingTelemetry telemetry;
    GuideStore store(2, telemetry);
    REQUIRE(store.put(event(1, 1, noon, 30min), noon) == GuidePutResult::stored);
    REQUIRE(store.put(event(2, 2, noon, 3h), noon) == GuidePutResult::stored);

    CHECK(store.put(event(3, 3, noon + 1h, 1h), noon + 10min) == GuidePutResult::capacity_full);
    CHECK(store.put(event(3, 3, noon + 1h, 1h), noon + 41min) == GuidePutResult::stored);
    CHECK(store.size() == 2);
    CHECK(store.put(event(4, 4, noon + 2h, 1h), noon + 50min) == GuidePutResult::capacity_full);
}

TEST_CASE("Writers on several threads lose no event", "[application][guide][store]")
{
    qvn::testing::RecordingTelemetry telemetry;
    GuideStore store(4000, telemetry);
    {
        std::vector<std::jthread> writers;
        writers.reserve(4);
        for (std::uint16_t service = 0; service < 4; ++service) {
            writers.emplace_back([&store, service] {
                for (std::uint16_t id = 0; id < 1000; ++id) {
                    static_cast<void>(store.put(event(service, id, noon, 1h), noon));
                    static_cast<void>(store.size());
                }
            });
        }
    }

    CHECK(store.size() == 4000);
    CHECK(store.events().size() == 4000);
}

TEST_CASE("The guide of a line-up names its channels by number and leaves out a service it does not list", "[application][guide][store]")
{
    qvn::testing::RecordingTelemetry telemetry;
    GuideStore store(8, telemetry);
    REQUIRE(store.put(event(1551, 1, noon + 1h, 1h, "Dopo"), noon) == GuidePutResult::stored);
    REQUIRE(store.put(event(1551, 2, noon, 1h, "Prima & <ora>"), noon) == GuidePutResult::stored);
    REQUIRE(store.put(event(9999, 3, noon, 1h, "Altrove"), noon) == GuidePutResult::stored);
    qvn::testing::SettableLineup lineup;
    lineup.listed = {NumberedService{ScannedService{8572, 203, ServiceId(1552), std::nullopt, "Rai 2"}, 2},
        NumberedService{ScannedService{8572, 203, ServiceId(1551), std::nullopt, "Rai <1>"}, 1},
        NumberedService{ScannedService{8572, 203, ServiceId(1551), std::nullopt, "Doppio"}, 501}};

    const std::string document = LineupGuide(lineup, store).document();

    CHECK_THAT(document, ContainsSubstring("<channel id=\"2\">\n    <display-name>Rai 2</display-name>"));
    CHECK_THAT(document, ContainsSubstring("<channel id=\"1\">\n    <display-name>Rai &lt;1&gt;</display-name>"));
    CHECK_THAT(document, !ContainsSubstring("Doppio") && !ContainsSubstring("Altrove") && !ContainsSubstring("id=\"501\""));
    const auto first = document.find("<title>Prima &amp; &lt;ora&gt;</title>");
    const auto second = document.find("<title>Dopo</title>");
    REQUIRE(first != std::string::npos);
    REQUIRE(second != std::string::npos);
    CHECK(first < second);
    CHECK_THAT(document, ContainsSubstring("<programme start=\"20261207120000 +0000\" stop=\"20261207130000 +0000\" channel=\"1\">"));
}

TEST_CASE("Events whose time XMLTV cannot hold are left out of the guide with one warning that counts them", "[application][guide][store][log]")
{
    /// @brief A source of events, one of which XMLTV cannot hold.
    class Unwritable final : public GuideEventSource {
    public:
        /// @inheritdoc
        std::vector<GuideEvent> events() const override
        {
            return {event(1, 1, noon, 1h, "Valid"), event(1, 2, std::chrono::sys_seconds::max() - 1s, 2s, "Far"), event(1, 3, noon, 0s, "Empty")};
        }
        /// @inheritdoc
        void visit(const std::function<void(const GuideEvent&)>& each) const override
        {
            for (const auto& held : events()) { each(held); }
        }

        /// @inheritdoc
        void report_invalid() const noexcept override {}
    };
    const Unwritable source;
    qvn::testing::SettableLineup lineup;
    lineup.listed = {NumberedService{ScannedService{8572, 203, ServiceId(1), std::nullopt, "Uno"}, 1}};
    qvn::testing::RecordingDiagnostics diagnostics;

    const std::string document = LineupGuide(lineup, source, diagnostics).document();

    CHECK_THAT(document, ContainsSubstring("<title>Valid</title>"));
    CHECK_THAT(document, !ContainsSubstring("Far"));
    CHECK(diagnostics.count(DiagnosticLevel::warning, "guide.xmltv") == 1);
    CHECK(diagnostics.last_message("guide.xmltv").starts_with("The XMLTV guide was written: 1 programmes on 1 channels"));
    const auto lines = diagnostics.lines();
    CHECK(std::ranges::any_of(lines, [](const auto& line) { return line.message == "2 events of the guide have a time XMLTV cannot hold and were left out."; }));
}

TEST_CASE("A line-up with no event still gives a well-formed guide with its channels", "[application][guide][store]")
{
    qvn::testing::RecordingTelemetry telemetry;
    const GuideStore store(8, telemetry);
    qvn::testing::SettableLineup lineup;
    lineup.listed = {NumberedService{ScannedService{1, 1, ServiceId(1), std::nullopt, "Solo"}, 7}};

    CHECK(LineupGuide(lineup, store).document()
        == "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<tv generator-info-name=\"qvntuner\">\n  <channel id=\"7\">\n"
           "    <display-name>Solo</display-name>\n  </channel>\n</tv>\n");
}

TEST_CASE("A full guide store re-arms its sweep after the wall clock moved backwards", "[application][guide][store]")
{
    qvn::testing::RecordingTelemetry telemetry;
    GuideStore store(1, telemetry);
    REQUIRE(store.put(event(1, 1, noon, 3h), noon) == GuidePutResult::stored);
    REQUIRE(store.put(event(1, 2, noon + 3h, 1h), noon + 2h) == GuidePutResult::capacity_full);
    REQUIRE(store.put(event(1, 1, noon + 1h, 10min), noon + 1h) == GuidePutResult::stored);
    CHECK(store.put(event(1, 2, noon + 1h + 11min, 1h), noon + 1h + 11min) == GuidePutResult::stored);
    const auto kept = store.events();
    REQUIRE(kept.size() == 1);
    CHECK(kept[0].event == 2);
}

TEST_CASE("A clock jump backwards retains running events and a day forward clears expired ones", "[application][guide][store]")
{
    qvn::testing::RecordingTelemetry telemetry;
    GuideStore store(2, telemetry);
    REQUIRE(store.put(event(1, 1, noon, 3h), noon) == GuidePutResult::stored);
    REQUIRE(store.put(event(1, 2, noon, 4h), noon) == GuidePutResult::stored);
    CHECK(store.put(event(1, 3, noon + 5h, 1h), noon + 2h) == GuidePutResult::capacity_full);
    CHECK(store.put(event(1, 3, noon + 5h, 1h), noon + 1h) == GuidePutResult::capacity_full);
    CHECK(store.size() == 2);
    REQUIRE(store.put(event(1, 4, noon + 24h, 1h), noon + 24h) == GuidePutResult::stored);
    CHECK(store.size() == 1);
    CHECK(store.events().front().event == 4);
}

TEST_CASE("A guide store never admits more than its capacity under 100000 distinct events", "[application][guide][store]")
{
    qvn::testing::RecordingTelemetry telemetry;
    GuideStore store(5000, telemetry);
    std::size_t accepted = 0;
    for (std::uint32_t index = 0; index < 100'000; ++index) {
        accepted += store.put(event(static_cast<std::uint16_t>(index / 50'000), static_cast<std::uint16_t>(index % 50'000), noon, 1h), noon) == GuidePutResult::stored;
    }
    CHECK(accepted == 5000);
    CHECK(store.size() == 5000);
    CHECK(store.events().size() == 5000);
}

TEST_CASE("A guide store refuses durations beyond the DVB event range and overflowing end times", "[application][guide][store]")
{
    qvn::testing::RecordingTelemetry telemetry;
    GuideStore store(8, telemetry);
    CHECK(store.put(event(1, 1, noon, 99h + 59min + 59s), noon) == GuidePutResult::stored);
    CHECK(store.put(event(1, 2, noon, 100h), noon) == GuidePutResult::invalid);
    CHECK(store.put(event(1, 3, std::chrono::sys_seconds::max() - 1s, 2s), noon) == GuidePutResult::invalid);
    CHECK(store.size() == 1);
}

TEST_CASE("A guide store refuses dates outside the XMLTV calendar before expiry", "[application][guide][boundary]")
{
    using namespace std::chrono;
    const sys_seconds first = sys_days(year(1) / 1 / 1);
    const sys_seconds calendar_end = sys_seconds(sys_days(year(9999) / 12 / 31)) + 23h + 59min + 59s;
    qvn::testing::RecordingTelemetry telemetry;
    GuideStore store(8, telemetry);
    CHECK(store.put(event(1, 1, first, 1s), first) == GuidePutResult::stored);
    CHECK(store.put(event(1, 2, calendar_end - 1s, 1s), first) == GuidePutResult::stored);
    CHECK(store.put(event(1, 3, first - 1s, 1s), first) == GuidePutResult::invalid);
    CHECK(store.put(event(1, 4, calendar_end, 1s), first) == GuidePutResult::invalid);
    CHECK(store.put(event(1, 5, calendar_end + 1s, 1s), first) == GuidePutResult::invalid);
    CHECK(store.put(event(1, 6, sys_seconds::min(), 1s), first) == GuidePutResult::invalid);
    CHECK(store.put(event(1, 7, sys_seconds::max() - 1s, 1s), first) == GuidePutResult::invalid);
    CHECK(store.size() == 2);
    CHECK(telemetry.count == 1);
}

TEST_CASE("Programme times remain ordered in UTC across both European daylight-saving transitions", "[application][guide][store]")
{
    using namespace std::chrono;
    const sys_seconds spring = sys_days(year(2026) / 3 / 29) + 30min;
    const sys_seconds autumn = sys_days(year(2026) / 10 / 25) + 30min;
    const std::vector events{
        event(1, 4, autumn + 1h, 30min, "Autumn after"),
        event(1, 2, spring + 1h, 30min, "Spring after"),
        event(1, 3, autumn, 1h, "Autumn before"),
        event(1, 1, spring, 1h, "Spring before")
    };
    const auto guide = GuideAssembler().assemble(events).value();
    CHECK_THAT(guide, ContainsSubstring("start=\"20260329003000 +0000\" stop=\"20260329013000 +0000\""));
    CHECK_THAT(guide, ContainsSubstring("start=\"20261025003000 +0000\" stop=\"20261025013000 +0000\""));
    CHECK(guide.find("Spring before") < guide.find("Spring after"));
    CHECK(guide.find("Spring after") < guide.find("Autumn before"));
    CHECK(guide.find("Autumn before") < guide.find("Autumn after"));
}

TEST_CASE("A lineup guide skips invalid events and shares the store's once-only warning", "[application][guide][boundary]")
{
    /// @brief Supplies invalid events alongside the store's valid events.
    class OverflowEvents final : public GuideEventSource {
    public:
        /// @brief Makes the source.
        /// @param store The store of the valid events.
        /// @param extra The invalid events.
        OverflowEvents(const GuideStore& store, std::vector<GuideEvent> extra) : store_(store), extra_(std::move(extra)) {}

        /// @inheritdoc
        [[nodiscard]] std::vector<GuideEvent> events() const override
        {
            auto events = store_.events();
            events.insert(events.end(), extra_.begin(), extra_.end());
            return events;
        }
        /// @inheritdoc
        void report_invalid() const noexcept override { store_.report_invalid(); }

    private:
        /// @brief The store of the valid events.
        const GuideStore& store_;
        /// @brief The invalid events.
        std::vector<GuideEvent> extra_;
    };
    qvn::testing::RecordingTelemetry telemetry;
    GuideStore store(8, telemetry);
    REQUIRE(store.put(event(1551, 1, noon, 1h, "Valid"), noon) == GuidePutResult::stored);
    qvn::testing::SettableLineup lineup;
    lineup.listed = {NumberedService{ScannedService{8572, 203, ServiceId(1551), std::nullopt, "One"}, 1},
        NumberedService{ScannedService{8572, 203, ServiceId(1552), std::nullopt, "Two"}, 2}};
    const OverflowEvents source(store, {event(1551, 1, std::chrono::sys_seconds::max() - 1s, 2s, "Invalid duplicate"),
        event(1552, 2, std::chrono::sys_seconds::min(), 1s, "Invalid other")});
    REQUIRE_FALSE(GuideAssembler().assemble(source.events()));
    const LineupGuide guide(lineup, source);
    const auto document = guide.document();
    CHECK_THAT(document, ContainsSubstring("<channel id=\"1\">") && ContainsSubstring("<channel id=\"2\">") && ContainsSubstring("<title>Valid</title>"));
    CHECK_THAT(document, !ContainsSubstring("Invalid duplicate") && !ContainsSubstring("Invalid other"));
    CHECK(guide.document() == document);
    const OverflowEvents zero(store, {event(1552, 3, noon, 0s, "Invalid zero")});
    CHECK(LineupGuide(lineup, zero).document() == document);
    CHECK(store.put(event(1, 4, noon, 0s), noon) == GuidePutResult::invalid);
    CHECK(telemetry.count == 1);
}

TEST_CASE("Invalid and full guide events warn once each under concurrent arrivals; expiry stays silent", "[application][guide][store][outcomes]")
{
    /// @brief Counts the reports by site.
    class Reports final : public Telemetry {
    public:
        /// @inheritdoc
        void report(TelemetryLevel level, std::string_view site, std::string_view) override
        {
            if (level != TelemetryLevel::warning) { ++wrong_level; }
            if (site == "guide.invalid") { ++invalid; }
            else if (site == "guide.capacity") { ++full; }
            else { ++unexpected; }
            if (store) { (void)store->size(); }
        }
        /// @brief The store the reports are made about.
        GuideStore* store = nullptr;
        /// @brief The reports of an invalid event, of a full store, of another site and of a level other than a warning.
        std::atomic<unsigned> invalid{0}, full{0}, unexpected{0}, wrong_level{0};
    } reports;
    GuideStore store(0, reports);
    reports.store = &store;
    CHECK(store.put(event(1, 1, noon - 2h, 1h), noon) == GuidePutResult::expired);
    CHECK(reports.invalid == 0);
    CHECK(reports.full == 0);
    std::atomic<unsigned> wrong_outcomes{0};
    {
        std::vector<std::jthread> writers;
        writers.reserve(8);
        for (unsigned index = 0; index < 8; ++index) {
            writers.emplace_back([&] {
                for (unsigned attempt = 0; attempt < 50; ++attempt) {
                    if (store.put(event(1, 1, noon, 0s), noon) != GuidePutResult::invalid) { ++wrong_outcomes; }
                    if (store.put(event(1, 2, noon, 1h), noon) != GuidePutResult::capacity_full) { ++wrong_outcomes; }
                }
            });
        }
    }
    CHECK(reports.invalid == 1);
    CHECK(reports.full == 1);
    CHECK(reports.wrong_level == 0);
    CHECK(reports.unexpected == 0);
    CHECK(wrong_outcomes == 0);
}

TEST_CASE("Unavailable telemetry cannot change guide refusal outcomes or valid data", "[application][guide][store]")
{
    /// @brief Telemetry that cannot take a report.
    class RefusedReport final : public Telemetry {
    public:
        /// @inheritdoc
        void report(TelemetryLevel, std::string_view, std::string_view) override { throw 7; }
    } reports;
    GuideStore store(1, reports);
    CHECK(store.put(event(1, 1, noon, 1h, "Kept"), noon) == GuidePutResult::stored);
    CHECK(store.put(event(1, 2, noon, 0s), noon) == GuidePutResult::invalid);
    CHECK(store.put(event(1, 2, noon, 1h), noon) == GuidePutResult::capacity_full);
    CHECK(store.refused_reports() == 2);
    REQUIRE(store.events().size() == 1);
    CHECK(store.events().front().title == "Kept");
}

TEST_CASE("An event announced again with nothing changed is not a new revision", "[application][guide][store]")
{
    qvn::testing::RecordingTelemetry telemetry;
    GuideStore store(8, telemetry);
    REQUIRE(store.put(event(1, 7, noon, 1h, "same"), noon) == GuidePutResult::stored);
    const auto before = store.revision();

    CHECK(store.put(event(1, 7, noon, 1h, "same"), noon) == GuidePutResult::stored);
    CHECK(store.revision() == before);
    CHECK(store.put(event(1, 7, noon, 1h, "changed"), noon) == GuidePutResult::stored);
    CHECK(store.revision() > before);
    CHECK(store.size() == 1);
}

TEST_CASE("A store visits each event once, and a source that only lists its events is visited through the list", "[application][guide][store]")
{
    qvn::testing::RecordingTelemetry telemetry;
    GuideStore store(8, telemetry);
    REQUIRE(store.put(event(1, 7, noon, 1h), noon) == GuidePutResult::stored);
    REQUIRE(store.put(event(2, 8, noon, 1h), noon) == GuidePutResult::stored);
    std::vector<std::uint16_t> seen;

    store.visit([&](const GuideEvent& each) { seen.push_back(each.event); });

    CHECK(seen == std::vector<std::uint16_t>{7, 8});
}

TEST_CASE("A visitor of the store may call back into it, and reads what the store held when the visit began", "[application][guide][store]")
{
    qvn::testing::RecordingTelemetry telemetry;
    GuideStore store(8, telemetry);
    REQUIRE(store.put(event(1, 7, noon, 1h, "first"), noon) == GuidePutResult::stored);
    REQUIRE(store.put(event(1, 8, noon + 1h, 1h, "second"), noon) == GuidePutResult::stored);
    std::vector<std::string> titles;

    store.visit([&](const GuideEvent& each) {
        static_cast<void>(store.put(event(1, 8, noon + 1h, 1h, "replaced"), noon));
        static_cast<void>(store.put(event(1, 9, noon + 2h, 1h, "added"), noon));
        titles.push_back(each.title);
    });

    CHECK(titles == std::vector<std::string>{"first", "second"});
    CHECK(store.size() == 3);

    titles.clear();
    store.visit_service({8572, 203, ServiceId(1)}, [&](const GuideEvent& each) {
        static_cast<void>(store.put(event(1, 10, noon + 3h, 1h, "later"), noon));
        titles.push_back(each.title + " of " + std::to_string(store.size()));
    });

    CHECK(titles == std::vector<std::string>{"first of 4", "replaced of 4", "added of 4"});
}

TEST_CASE("The channels on the air read from a store are those read from a copy of its events", "[application][guide][store]")
{
    qvn::testing::RecordingTelemetry telemetry;
    GuideStore store(8, telemetry);
    REQUIRE(store.put(event(1, 7, noon - 10min, 1h, "on"), noon) == GuidePutResult::stored);
    REQUIRE(store.put(event(1, 8, noon + 1h, 1h, "next"), noon) == GuidePutResult::stored);
    REQUIRE(store.put(event(2, 9, noon - 3h, 1h, "ended"), noon - 3h) == GuidePutResult::stored);
    const std::vector<NumberedService> lineup{NumberedService{ScannedService{8572, 203, ServiceId(1), std::nullopt, "one"}, 1},
        NumberedService{ScannedService{8572, 203, ServiceId(2), std::nullopt, "two"}, 2}};

    const auto from_store = GuideNowReader().read_from(lineup, store, noon);
    const auto from_copy = GuideNowReader().read(lineup, store.events(), noon);

    REQUIRE(from_store.size() == 2);
    REQUIRE(from_copy.size() == 2);
    CHECK(qvn::testing::present(from_store[0].now).title == "on");
    CHECK(qvn::testing::present(from_store[0].next).title == "next");
    CHECK_FALSE(from_store[1].now.has_value());
    for (std::size_t at = 0; at < 2; ++at) {
        CHECK(from_store[at].now == from_copy[at].now);
        CHECK(from_store[at].next == from_copy[at].next);
    }
}

TEST_CASE("Every event a full store refuses is counted, though the warning is written once", "[application][guide][store]")
{
    qvn::testing::RecordingTelemetry telemetry;
    GuideStore store(1, telemetry);
    REQUIRE(store.put(event(1, 1, noon, 1h), noon) == GuidePutResult::stored);
    CHECK(store.capacity_refusals() == 0);

    for (std::uint16_t id = 2; id < 5; ++id) { CHECK(store.put(event(1, id, noon, 1h), noon) == GuidePutResult::capacity_full); }

    CHECK(store.capacity_refusals() == 3);
    CHECK(telemetry.count == 1);
}

TEST_CASE("The guide document is built again only when the line-up or an event changed", "[application][guide][cache]")
{
    /// @brief An event source that counts its reads and may report a revision.
    class CountingEvents final : public GuideEventSource {
    public:
        /// @brief Makes the source.
        /// @param store The store.
        /// @param tells Whether the source reports a revision.
        CountingEvents(const GuideStore& store, bool tells) : store_(store), tells_(tells) {}

        /// @inheritdoc
        [[nodiscard]] std::vector<GuideEvent> events() const override
        {
            ++reads;
            return store_.events();
        }

        /// @inheritdoc
        [[nodiscard]] std::optional<std::uint64_t> content_revision() const noexcept override
        {
            return tells_ ? store_.content_revision() : std::nullopt;
        }

        /// @inheritdoc
        void report_invalid() const noexcept override { store_.report_invalid(); }

        /// @brief The reads of the events.
        mutable unsigned reads = 0;

    private:
        /// @brief The store.
        const GuideStore& store_;
        /// @brief Whether the source reports a revision.
        bool tells_;
    };
    qvn::testing::RecordingTelemetry telemetry;
    GuideStore store(8, telemetry);
    REQUIRE(store.put(event(1551, 1, noon, 1h, "First"), noon) == GuidePutResult::stored);
    qvn::testing::SettableLineup lineup;
    lineup.listed = {NumberedService{ScannedService{8572, 203, ServiceId(1551), std::nullopt, "One"}, 1}};
    const CountingEvents telling(store, true);
    const CountingEvents silent(store, false);
    const LineupGuide guide(lineup, telling);
    const LineupGuide unsure(lineup, silent);

    const auto first = guide.document();
    const auto again = guide.document();
    CHECK(again == first);
    CHECK(telling.reads == 1);

    REQUIRE(store.put(event(1551, 2, noon + 1h, 1h, "Second"), noon) == GuidePutResult::stored);
    const auto grown = guide.document();
    CHECK_THAT(grown, ContainsSubstring("<title>Second</title>"));
    CHECK(telling.reads == 2);

    lineup.listed.push_back(NumberedService{ScannedService{8572, 203, ServiceId(1552), std::nullopt, "Two"}, 2});
    CHECK_THAT(guide.document(), ContainsSubstring("<channel id=\"2\">"));
    CHECK(telling.reads == 3);

    static_cast<void>(unsure.document());
    static_cast<void>(unsure.document());
    CHECK(silent.reads == 2);
}

namespace {

/// @brief Forwards a store and counts the walks over every event, which a reader of one channel must not make.
class WalkCounting final : public GuideEventSource {
public:
    /// @brief Makes the source.
    /// @param store The store.
    explicit WalkCounting(const GuideStore& store) : store_(store) {}

    /// @inheritdoc
    [[nodiscard]] std::vector<GuideEvent> events() const override { return store_.events(); }

    /// @inheritdoc
    void visit(const std::function<void(const GuideEvent&)>& each) const override
    {
        ++walks;
        store_.visit(each);
    }

    /// @inheritdoc
    void visit_service(const qvn::domain::ServiceIdentity& service, const std::function<void(const GuideEvent&)>& each) const override { store_.visit_service(service, each); }

    /// @inheritdoc
    void report_invalid() const noexcept override {}

    /// @brief The walks over every event.
    mutable int walks = 0;

private:
    /// @brief The store.
    const GuideStore& store_;
};

} // namespace

TEST_CASE("The events of one service are read without those of its neighbours, at the edges of every number", "[application][guide][store]")
{
    qvn::testing::RecordingTelemetry telemetry;
    GuideStore store(1000, telemetry);
    const std::uint16_t numbers[] = {0, 1, 2, 255, 256, 65534, 65535};
    const std::uint16_t ids[] = {0, 1, 65535};
    for (const std::uint16_t network : {std::uint16_t{8572}, std::uint16_t{8573}}) {
        for (const std::uint16_t stream : {std::uint16_t{203}, std::uint16_t{204}}) {
            for (const auto number : numbers) {
                for (const auto id : ids) {
                    REQUIRE(store.put(GuideEvent{network, stream, ServiceId(number), id, noon, 1h, "t", {}}, noon - 1h) == GuidePutResult::stored);
                }
            }
        }
    }

    for (const std::uint16_t network : {std::uint16_t{8572}, std::uint16_t{8573}, std::uint16_t{1}}) {
        for (const std::uint16_t stream : {std::uint16_t{203}, std::uint16_t{204}}) {
            for (const auto number : numbers) {
                const qvn::domain::ServiceIdentity service{network, stream, ServiceId(number)};
                std::vector<std::uint16_t> read;
                store.visit_service(service, [&](const GuideEvent& each) {
                    CHECK(each.identity() == service);
                    read.push_back(each.event);
                });
                std::vector<std::uint16_t> expected;
                for (const auto& each : store.events()) {
                    if (each.identity() == service) { expected.push_back(each.event); }
                }
                CHECK(read == expected);
            }
        }
    }
    std::size_t none = 0;
    store.visit_service({8572, 203, ServiceId(3)}, [&](const GuideEvent&) { ++none; });
    CHECK(none == 0);
}

TEST_CASE("A window of one channel is read from the events of that channel and never walks the store", "[application][guide][store][window]")
{
    qvn::testing::RecordingTelemetry telemetry;
    GuideStore store(6000, telemetry);
    for (std::uint16_t number = 1; number <= 100; ++number) {
        for (std::uint16_t id = 0; id < 50; ++id) {
            REQUIRE(store.put(event(number, id, noon + std::chrono::hours(id), 1h), noon - 1h) == GuidePutResult::stored);
        }
    }
    const WalkCounting source(store);
    const auto channel = NumberedService{ScannedService{8572, 203, ServiceId(42), std::nullopt, "Rai 1"}, 1};
    const auto window = GuideWindow::make(noon + 10h, noon + 20h);
    REQUIRE(window);

    const auto read = GuideWindowReader().read(channel, source, *window);

    CHECK(source.walks == 0);
    // An event ending as the window starts is out.
    REQUIRE(read.size() == 10);
    for (const auto& each : read) { CHECK(each.service == ServiceId(42)); }
    CHECK(read.front().event == 10);
    CHECK(read.back().event == 19);
}