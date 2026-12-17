#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "cabi/handles.hpp"
#include "cabi/records.hpp"
#include "qvntuner/qvntuner.h"

using qvn::cabi::Records;

namespace {

/// @brief Makes a snapshot of two channels, the first with two components.
/// @return The snapshot.
std::unique_ptr<qvn_channels> two_channels()
{
    qvntuner::Channel first{1, "Uno", 1, 2, 3, 546'000'000, {}};
    first.details.provider = "Rete";
    first.details.streams = std::vector<qvntuner::Stream>{qvntuner::VideoStream{0x100, qvntuner::VideoCodec::hevc},
        qvntuner::AudioStream{0x101, qvntuner::AudioCodec::aac, "ita", qvntuner::AudioPurpose::unspecified}};
    const qvntuner::Channel second{2, "Due", 1, 2, 4, 562'000'000, {}};
    auto snapshot = std::make_unique<qvn_channels>();
    snapshot->channels = {first, second};
    for (const auto& channel : snapshot->channels) { snapshot->components.push_back(Records().components_of(channel)); }
    return snapshot;
}

/// @brief Makes an event with two genres and two ratings.
/// @param title The title.
/// @return The event.
qvntuner::GuideEvent event_named(std::string title)
{
    qvntuner::GuideEvent event;
    event.title = std::move(title);
    event.genres = {"Movie/Drama", "News"};
    event.ratings = {{"ITA", 14}, {"FRA", 12}};
    return event;
}

} // namespace

TEST_CASE("A channel of a snapshot is read by position, with the components of its service", "[cabi][snapshot][channels]")
{
    const auto snapshot = two_channels();
    qvn_channel channel{};
    channel.struct_size = sizeof channel;
    qvn_component component{};
    component.struct_size = sizeof component;

    REQUIRE(qvn_channels_count(snapshot.get()) == 2);
    REQUIRE(qvn_channels_get(snapshot.get(), 0, &channel) == QVN_STATUS_OK);
    CHECK(std::string(channel.name) == "Uno");
    CHECK(std::string(channel.provider) == "Rete");
    CHECK(channel.component_count == 2);
    REQUIRE(qvn_channels_component(snapshot.get(), 0, 1, &component) == QVN_STATUS_OK);
    CHECK(component.kind == QVN_COMPONENT_AUDIO);
    CHECK(component.codec == QVN_AUDIO_AAC);
    CHECK(std::string(component.language) == "ita");
    REQUIRE(qvn_channels_get(snapshot.get(), 1, &channel) == QVN_STATUS_OK);
    CHECK(std::string(channel.name) == "Due");
    CHECK(channel.component_count == 0);
}

TEST_CASE("A position the snapshot does not have, a null handle and a small structure are refused", "[cabi][snapshot][channels]")
{
    const auto snapshot = two_channels();
    qvn_channel channel{};
    channel.struct_size = sizeof channel;
    qvn_component component{};
    component.struct_size = sizeof component;
    qvn_channel small{};
    // Below the 72 bytes of the first version.
    small.struct_size = 64;
    qvn_channel first{};
    first.struct_size = 72;

    CHECK(qvn_channels_get(snapshot.get(), 2, &channel) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_channels_get(nullptr, 0, &channel) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_channels_get(snapshot.get(), 0, nullptr) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_channels_get(snapshot.get(), 0, &small) == QVN_STATUS_INVALID_ARGUMENT);
    // The first version is accepted; later fields stay as left.
    CHECK(qvn_channels_get(snapshot.get(), 0, &first) == QVN_STATUS_OK);
    CHECK(first.number != 0);
    CHECK(first.logo_version == nullptr);
    CHECK(qvn_channels_component(snapshot.get(), 2, 0, &component) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_channels_component(snapshot.get(), 0, 2, &component) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_channels_component(snapshot.get(), 1, 0, &component) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_channels_component(nullptr, 0, 0, &component) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_channels_component(snapshot.get(), 0, 0, nullptr) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_channels_count(nullptr) == 0);
    qvn_channels_destroy(nullptr);
}

TEST_CASE("The lists of texts and the texts give what they hold and nothing for a position past the end", "[cabi][snapshot][text]")
{
    const auto list = std::make_unique<qvn_strings>(std::vector<std::string>{"alfa", "beta"});
    const auto text = std::make_unique<qvn_text>(std::string("<tv/>"));

    CHECK(qvn_strings_count(list.get()) == 2);
    CHECK(std::string(qvn_strings_get(list.get(), 1)) == "beta");
    CHECK(qvn_strings_get(list.get(), 2) == nullptr);
    CHECK(qvn_strings_get(nullptr, 0) == nullptr);
    CHECK(qvn_strings_count(nullptr) == 0);
    CHECK(std::string(qvn_text_data(text.get())) == "<tv/>");
    CHECK(qvn_text_size(text.get()) == 5);
    CHECK(qvn_text_data(nullptr) == nullptr);
    CHECK(qvn_text_size(nullptr) == 0);
    qvn_text_destroy(nullptr);
}

TEST_CASE("A scan report gives its counters, each band and each name of the preview", "[cabi][snapshot][scan]")
{
    qvntuner::ScanStatus status;
    status.band = {{546'000'000, 4}, {562'000'000, std::nullopt}};
    status.preview = {"Uno", "Due"};
    const auto report = std::make_unique<qvn_scan_report>(status);
    qvn_scan_status counters{};
    counters.struct_size = sizeof counters;
    qvn_scan_band band{};
    band.struct_size = sizeof band;

    REQUIRE(qvn_scan_report_status(report.get(), &counters) == QVN_STATUS_OK);
    CHECK(counters.band_count == 2);
    CHECK(counters.preview_count == 2);
    REQUIRE(qvn_scan_report_band(report.get(), 1, &band) == QVN_STATUS_OK);
    CHECK(band.has_services == 0);
    CHECK(band.frequency_hz == 562'000'000);
    CHECK(std::string(qvn_scan_report_preview(report.get(), 1)) == "Due");
    CHECK(qvn_scan_report_preview(report.get(), 2) == nullptr);
    CHECK(qvn_scan_report_preview(nullptr, 0) == nullptr);
    CHECK(qvn_scan_report_band(report.get(), 2, &band) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_scan_report_band(nullptr, 0, &band) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_scan_report_band(report.get(), 0, nullptr) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_scan_report_status(nullptr, &counters) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_scan_report_status(report.get(), nullptr) == QVN_STATUS_INVALID_ARGUMENT);
    qvn_scan_report_destroy(nullptr);
}

TEST_CASE("A guide snapshot gives the event on the air and the next one, with genres and ratings", "[cabi][snapshot][guide]")
{
    auto snapshot = std::make_unique<qvn_guide>();
    snapshot->entries.push_back(qvntuner::ChannelGuide{5, "Cinque", event_named("Adesso"), event_named("Dopo")});
    snapshot->entries.push_back(qvntuner::ChannelGuide{6, "Sei", std::nullopt, event_named("Solo dopo")});
    qvn_channel_guide entry{};
    entry.struct_size = sizeof entry;
    qvn_guide_event event{};
    event.struct_size = sizeof event;
    qvn_guide_rating rating{};
    rating.struct_size = sizeof rating;

    REQUIRE(qvn_guide_count(snapshot.get()) == 2);
    REQUIRE(qvn_guide_get(snapshot.get(), 1, &entry) == QVN_STATUS_OK);
    CHECK(entry.has_now == 0);
    CHECK(entry.has_next == 1);
    REQUIRE(qvn_guide_get_event(snapshot.get(), 0, 0, &event) == QVN_STATUS_OK);
    CHECK(std::string(event.title) == "Adesso");
    CHECK(event.genre_count == 2);
    CHECK(std::string(qvn_guide_get_genre(snapshot.get(), 0, 0, 1)) == "News");
    REQUIRE(qvn_guide_get_rating(snapshot.get(), 0, 1, 1, &rating) == QVN_STATUS_OK);
    CHECK(rating.age == 12);
    CHECK(std::string(rating.country) == "FRA");
    REQUIRE(qvn_guide_get_event(snapshot.get(), 1, 1, &event) == QVN_STATUS_OK);
    CHECK(std::string(event.title) == "Solo dopo");
}

TEST_CASE("An entry, a slot, an event or a position the guide does not have is refused", "[cabi][snapshot][guide]")
{
    auto snapshot = std::make_unique<qvn_guide>();
    snapshot->entries.push_back(qvntuner::ChannelGuide{6, "Sei", std::nullopt, event_named("Dopo")});
    qvn_channel_guide entry{};
    entry.struct_size = sizeof entry;
    qvn_guide_event event{};
    event.struct_size = sizeof event;
    qvn_guide_rating rating{};
    rating.struct_size = sizeof rating;

    CHECK(qvn_guide_get(snapshot.get(), 1, &entry) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_guide_get(nullptr, 0, &entry) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_guide_get(snapshot.get(), 0, nullptr) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_guide_get_event(snapshot.get(), 0, 0, &event) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_guide_get_event(snapshot.get(), 0, 2, &event) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_guide_get_event(snapshot.get(), 1, 1, &event) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_guide_get_event(snapshot.get(), 0, 1, nullptr) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_guide_get_genre(snapshot.get(), 0, 1, 2) == nullptr);
    CHECK(qvn_guide_get_genre(snapshot.get(), 0, 0, 0) == nullptr);
    CHECK(qvn_guide_get_genre(nullptr, 0, 1, 0) == nullptr);
    CHECK(qvn_guide_get_rating(snapshot.get(), 0, 1, 2, &rating) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_guide_get_rating(snapshot.get(), 0, 0, 0, &rating) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_guide_get_rating(snapshot.get(), 0, 1, 0, nullptr) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_guide_count(nullptr) == 0);
    qvn_guide_destroy(nullptr);
}

TEST_CASE("A signal snapshot gives the reading of each tuner by its index", "[cabi][snapshot][signal]")
{
    const auto snapshot = std::make_unique<qvn_signal>();
    snapshot->readings = {std::nullopt, qvntuner::SignalReading{1, true, qvntuner::SignalMeasure{70, qvntuner::SignalMeasure::Unit::percent}, std::nullopt, std::nullopt}};
    qvn_signal_reading reading{};
    reading.struct_size = sizeof reading;

    REQUIRE(qvn_signal_count(snapshot.get()) == 2);
    REQUIRE(qvn_signal_get(snapshot.get(), 1, &reading) == QVN_STATUS_OK);
    CHECK(reading.tuner == 1);
    CHECK(reading.available == 1);
    CHECK(reading.strength == 70);
    CHECK(qvn_signal_get(snapshot.get(), 2, &reading) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_signal_get(nullptr, 0, &reading) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_signal_get(snapshot.get(), 0, nullptr) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_signal_count(nullptr) == 0);
    qvn_signal_destroy(nullptr);
}