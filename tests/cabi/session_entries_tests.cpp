#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "../support/eventually.hpp"
#include "../support/logo_images.hpp"
#include "fixtures.hpp"

using qvn::cabi::testing::open_handle;
using qvn::cabi::testing::three_channels;

namespace {

/// @brief Makes the state of a fake backend.
/// @return The state.
std::shared_ptr<qvn::testing::FakeBackendState> new_state()
{
    return std::make_shared<qvn::testing::FakeBackendState>();
}

/// @brief Makes a PNG image of a size.
/// @param size The size in bytes.
/// @return The image.
std::vector<uint8_t> logo_image(std::size_t size) { return qvn::testing::logo_image<uint8_t>(qvn::testing::LogoImage::png, size, 0x22); }

/// @brief Makes a JPEG image of a size.
/// @param size The size in bytes.
/// @return The image.
std::vector<uint8_t> jpeg_image(std::size_t size) { return qvn::testing::logo_image<uint8_t>(qvn::testing::LogoImage::jpeg, size, 0x22); }

} // namespace

TEST_CASE("The line-up of a session is a snapshot in the order of the numbers, with the identity of each channel", "[cabi][session]")
{
    const auto session = open_handle(new_state(), three_channels());
    qvn_channels* channels = nullptr;

    REQUIRE(qvn_session_channels(session.get(), &channels) == QVN_STATUS_OK);

    REQUIRE(qvn_channels_count(channels) == 3);
    const std::uint32_t numbers[] = {3, 12, 40};
    for (std::uint64_t index = 0; index < 3; ++index) {
        qvn_channel channel{};
        channel.struct_size = sizeof channel;
        REQUIRE(qvn_channels_get(channels, index, &channel) == QVN_STATUS_OK);
        CHECK(channel.number == numbers[index]);
        CHECK(std::string(channel.name) == "Rete");
        CHECK(channel.original_network == 1);
        CHECK(channel.components_known == 0);
        CHECK(channel.component_count == 0);
    }
    qvn_channel last{};
    last.struct_size = sizeof last;
    REQUIRE(qvn_channels_get(channels, 2, &last) == QVN_STATUS_OK);
    CHECK(last.frequency_hz == 682'000'000);
    qvn_channels_destroy(channels);
}

TEST_CASE("The origin of the line-up and the plans are read from the session", "[cabi][session]")
{
    const auto restored = open_handle(new_state(), three_channels());
    const auto empty = open_handle(new_state());
    std::uint32_t origin = 99;
    qvn_strings* plans = nullptr;

    CHECK(qvn_session_lineup_origin(restored.get(), &origin) == QVN_STATUS_OK);
    CHECK(origin == QVN_LINEUP_RESTORED);
    CHECK(qvn_session_lineup_origin(empty.get(), &origin) == QVN_STATUS_OK);
    CHECK(origin == QVN_LINEUP_EMPTY);
    REQUIRE(qvn_session_plans(empty.get(), &plans) == QVN_STATUS_OK);
    REQUIRE(qvn_strings_count(plans) == 1);
    CHECK(std::string(qvn_strings_get(plans, 0)) == "one");
    qvn_strings_destroy(plans);
}

TEST_CASE("A scan runs, reports its bands and its preview, and ends with the line-up it found", "[cabi][session][scan]")
{
    const auto state = new_state();
    {
        const std::scoped_lock lock(state->mutex);
        state->lockable = {546'000'000};
        state->services = {qvn::application::ScannedService{1, 1, qvn::domain::ServiceId(0x10), std::nullopt, "Prova"}};
    }
    const auto session = open_handle(state);

    REQUIRE(qvn_session_start_scan(session.get(), "one") == QVN_STATUS_OK);
    qvn_scan_status status{};
    status.struct_size = sizeof status;
    qvn_scan_report* report = nullptr;
    REQUIRE(qvn::testing::eventually([&] {
        qvn_scan_report_destroy(report);
        report = nullptr;
        return qvn_session_scan_status(session.get(), &report) == QVN_STATUS_OK && qvn_scan_report_status(report, &status) == QVN_STATUS_OK &&
            status.outcome != QVN_SCAN_NONE;
    }));

    CHECK(status.outcome == QVN_SCAN_COMPLETED);
    CHECK(status.running == 0);
    CHECK(status.services == 1);
    CHECK(status.generation == 1);
    REQUIRE(status.band_count == 1);
    REQUIRE(status.preview_count == 1);
    qvn_scan_band band{};
    band.struct_size = sizeof band;
    REQUIRE(qvn_scan_report_band(report, 0, &band) == QVN_STATUS_OK);
    CHECK(band.frequency_hz == 546'000'000);
    CHECK(band.has_services == 1);
    CHECK(band.services == 1);
    CHECK(std::string(qvn_scan_report_preview(report, 0)) == "Prova");
    qvn_scan_report_destroy(report);
    std::uint32_t origin = 0;
    CHECK(qvn_session_lineup_origin(session.get(), &origin) == QVN_STATUS_OK);
    CHECK(origin == QVN_LINEUP_SCANNED);
}

TEST_CASE("A scan is refused for a plan the table lacks, and stopping with none running is not a fault", "[cabi][session][scan]")
{
    const auto session = open_handle(new_state());

    CHECK(qvn_session_start_scan(session.get(), "mars") == QVN_STATUS_UNKNOWN_PLAN);
    CHECK(qvn_session_stop_scan(session.get()) == QVN_STATUS_OK);
}

TEST_CASE("A channel that is not in the line-up is not opened and leaves no handle", "[cabi][session][stream]")
{
    const auto session = open_handle(new_state(), three_channels());
    qvn_stream* stream = reinterpret_cast<qvn_stream*>(1);

    CHECK(qvn_session_open_channel(session.get(), 99, &stream) == QVN_STATUS_UNKNOWN_CHANNEL);
    CHECK(stream == nullptr);
}

TEST_CASE("The guide of a line-up with no event gives an entry for each channel with nothing on the air", "[cabi][session][guide]")
{
    const auto session = open_handle(new_state(), three_channels());
    qvn_guide* guide = nullptr;
    qvn_text* document = nullptr;

    REQUIRE(qvn_session_guide_now(session.get(), &guide) == QVN_STATUS_OK);
    REQUIRE(qvn_session_guide_xmltv(session.get(), &document) == QVN_STATUS_OK);

    REQUIRE(qvn_guide_count(guide) == 3);
    qvn_channel_guide entry{};
    entry.struct_size = sizeof entry;
    REQUIRE(qvn_guide_get(guide, 0, &entry) == QVN_STATUS_OK);
    CHECK(entry.number == 3);
    CHECK(entry.has_now == 0);
    CHECK(entry.has_next == 0);
    qvn_guide_event event{};
    event.struct_size = sizeof event;
    CHECK(qvn_guide_get_event(guide, 0, 0, &event) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(std::string(qvn_text_data(document)).contains("<tv"));
    CHECK(std::strlen(qvn_text_data(document)) == qvn_text_size(document));
    qvn_guide_destroy(guide);
    qvn_text_destroy(document);
}

TEST_CASE("The clocks are not compared until a time table was read, and the refresh has not run", "[cabi][session][guide]")
{
    const auto session = open_handle(new_state(), three_channels());
    qvn_clock_comparison clock{};
    clock.struct_size = sizeof clock;
    qvn_guide_refresh_status refresh{};
    refresh.struct_size = sizeof refresh;

    CHECK(qvn_session_clock_check(session.get(), &clock) == QVN_STATUS_OK);
    CHECK(qvn_session_guide_refresh_status(session.get(), &refresh) == QVN_STATUS_OK);

    CHECK(clock.available == 0);
    CHECK(refresh.running == 0);
    CHECK(refresh.outcome == QVN_REFRESH_NONE);
    CHECK(refresh.has_refusal == 0);
}

TEST_CASE("A refresh of the guide is refused on an empty line-up, and stopping with none running is not a fault", "[cabi][session][guide]")
{
    const auto session = open_handle(new_state());

    CHECK(qvn_session_start_guide_refresh(session.get()) == QVN_STATUS_GUIDE_REFRESH_EMPTY_LINEUP);
    CHECK(qvn_session_stop_guide_refresh(session.get()) == QVN_STATUS_OK);
}

TEST_CASE("The signal snapshot has an entry for each tuner and none is open yet", "[cabi][session][signal]")
{
    const auto session = open_handle(new_state(), three_channels());
    qvn_signal* signal = nullptr;

    REQUIRE(qvn_session_signal(session.get(), &signal) == QVN_STATUS_OK);

    REQUIRE(qvn_signal_count(signal) == 1);
    qvn_signal_reading reading{};
    reading.struct_size = sizeof reading;
    REQUIRE(qvn_signal_get(signal, 0, &reading) == QVN_STATUS_OK);
    CHECK(reading.tuner == 0);
    CHECK(reading.available == 0);
    qvn_signal_destroy(signal);
}

TEST_CASE("A null session or a null address is refused by each function of the session", "[cabi][session][arguments]")
{
    const auto session = open_handle(new_state(), three_channels());
    qvn_channels* channels = nullptr;
    qvn_strings* plans = nullptr;
    qvn_scan_report* report = nullptr;
    qvn_stream* stream = nullptr;
    qvn_guide* guide = nullptr;
    qvn_text* document = nullptr;
    qvn_signal* signal = nullptr;
    std::uint32_t origin = 0;
    qvn_clock_comparison clock{};
    clock.struct_size = sizeof clock;
    qvn_guide_refresh_status refresh{};
    refresh.struct_size = sizeof refresh;

    CHECK(qvn_session_lineup_origin(nullptr, &origin) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_session_lineup_origin(session.get(), nullptr) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_session_channels(nullptr, &channels) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_session_channels(session.get(), nullptr) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_session_plans(nullptr, &plans) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_session_plans(session.get(), nullptr) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_session_start_scan(nullptr, nullptr) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_session_stop_scan(nullptr) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_session_scan_status(nullptr, &report) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_session_scan_status(session.get(), nullptr) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_session_open_channel(nullptr, 3, &stream) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_session_open_channel(session.get(), 3, nullptr) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_session_guide_now(nullptr, &guide) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_session_guide_now(session.get(), nullptr) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_session_guide_xmltv(nullptr, &document) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_session_guide_xmltv(session.get(), nullptr) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_session_clock_check(nullptr, &clock) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_session_clock_check(session.get(), nullptr) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_session_start_guide_refresh(nullptr) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_session_stop_guide_refresh(nullptr) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_session_guide_refresh_status(nullptr, &refresh) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_session_guide_refresh_status(session.get(), nullptr) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_session_signal(nullptr, &signal) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_session_signal(session.get(), nullptr) == QVN_STATUS_INVALID_ARGUMENT);
}

TEST_CASE("A structure smaller than the first version is refused where a session fills one", "[cabi][session][arguments]")
{
    const auto session = open_handle(new_state(), three_channels());
    qvn_clock_comparison clock{};
    clock.struct_size = sizeof clock - 1;
    qvn_guide_refresh_status refresh{};
    refresh.struct_size = 8;

    CHECK(qvn_session_clock_check(session.get(), &clock) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_session_guide_refresh_status(session.get(), &refresh) == QVN_STATUS_INVALID_ARGUMENT);
}

TEST_CASE("A session that threw in a role answers with the status of the C++ interface, not a fault of the boundary", "[cabi][session][faults]")
{
    const auto state = new_state();
    const auto session = open_handle(state, three_channels());
    qvn_stream* stream = nullptr;
    state->stream_fault = qvn::testing::Fault::runtime;

    CHECK(qvn_session_open_channel(session.get(), 3, &stream) == QVN_STATUS_TUNER_FAILED);
    CHECK(stream == nullptr);
}

TEST_CASE("A logo is set by identity, read back as a snapshot and shown by the channel that carries it", "[cabi][session][logo]")
{
    const auto session = open_handle(new_state(), three_channels());
    const auto image = logo_image(120);
    uint32_t format = 99;

    REQUIRE(qvn_session_logo_set(session.get(), 1, 1, 2, image.data(), image.size(), &format) == QVN_STATUS_OK);
    CHECK(format == QVN_LOGO_PNG);

    qvn_logo* logo = nullptr;
    REQUIRE(qvn_session_logo_get(session.get(), 1, 1, 2, &logo) == QVN_STATUS_OK);
    qvn_logo_info info{};
    info.struct_size = sizeof info;
    REQUIRE(qvn_logo_get_info(logo, &info) == QVN_STATUS_OK);
    CHECK(info.format == QVN_LOGO_PNG);
    CHECK(info.size == 120);
    CHECK(std::string(info.content_type) == "image/png");
    CHECK(std::string(info.version).size() == 32);
    CHECK(std::vector<uint8_t>(info.bytes, info.bytes + info.size) == image);

    qvn_channels* channels = nullptr;
    REQUIRE(qvn_session_channels(session.get(), &channels) == QVN_STATUS_OK);
    int with_logo = 0;
    for (uint64_t index = 0; index < qvn_channels_count(channels); ++index) {
        qvn_channel channel{};
        channel.struct_size = sizeof channel;
        REQUIRE(qvn_channels_get(channels, index, &channel) == QVN_STATUS_OK);
        if (channel.has_logo == 0) {
            CHECK(std::string(channel.logo_version).empty());
            continue;
        }
        ++with_logo;
        CHECK(channel.service == 2);
        CHECK(channel.logo_format == QVN_LOGO_PNG);
        CHECK(channel.logo_size == 120);
        CHECK(std::string(channel.logo_version) == info.version);
    }
    CHECK(with_logo == 1);
    qvn_channels_destroy(channels);
    qvn_logo_destroy(logo);
    qvn_logo_destroy(nullptr);
}

TEST_CASE("A logo that is absent, refused or removed says so with its own status", "[cabi][session][logo]")
{
    const auto session = open_handle(new_state());
    const auto image = logo_image(64);
    const std::vector<uint8_t> svg{0x3C, 0x73, 0x76, 0x67};
    qvn_logo* logo = reinterpret_cast<qvn_logo*>(1);

    CHECK(qvn_session_logo_get(session.get(), 5, 6, 7, &logo) == QVN_STATUS_LOGO_ABSENT);
    CHECK(logo == nullptr);
    CHECK(qvn_session_logo_remove(session.get(), 5, 6, 7) == QVN_STATUS_LOGO_ABSENT);
    CHECK(qvn_session_logo_set(session.get(), 5, 6, 7, svg.data(), svg.size(), nullptr) == QVN_STATUS_LOGO_UNSUPPORTED);
    CHECK(qvn_session_logo_set(session.get(), 5, 6, 7, image.data(), 0, nullptr) == QVN_STATUS_LOGO_TOO_LARGE);
    CHECK(qvn_session_logo_set(session.get(), 5, 6, 7, nullptr, 0, nullptr) == QVN_STATUS_LOGO_TOO_LARGE);
    const auto huge = logo_image(QVN_LOGO_MAX_BYTES + 1);
    CHECK(qvn_session_logo_set(session.get(), 5, 6, 7, huge.data(), huge.size(), nullptr) == QVN_STATUS_LOGO_TOO_LARGE);
    CHECK(qvn_session_logo_set(session.get(), 5, 6, 7, image.data(), UINT64_MAX, nullptr) == QVN_STATUS_LOGO_TOO_LARGE);
    REQUIRE(qvn_session_logo_set(session.get(), 5, 6, 7, image.data(), image.size(), nullptr) == QVN_STATUS_OK);
    CHECK(qvn_session_logo_remove(session.get(), 5, 6, 7) == QVN_STATUS_OK);
    CHECK(qvn_session_logo_remove(session.get(), 5, 6, 7) == QVN_STATUS_LOGO_ABSENT);
}

TEST_CASE("A logo call with a null handle, a null image of a length or an identifier above 65535 is an invalid argument", "[cabi][session][logo]")
{
    const auto session = open_handle(new_state());
    const auto image = logo_image(64);
    qvn_logo* logo = nullptr;
    uint32_t format = 77;

    CHECK(qvn_session_logo_get(nullptr, 1, 1, 1, &logo) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_session_logo_get(session.get(), 1, 1, 1, nullptr) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_session_logo_get(session.get(), 65536, 1, 1, &logo) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_session_logo_get(session.get(), 1, 1, 0xFFFFFFFFu, &logo) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_session_logo_set(nullptr, 1, 1, 1, image.data(), image.size(), nullptr) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_session_logo_set(session.get(), 1, 65536, 1, image.data(), image.size(), &format) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(format == 0);
    CHECK(qvn_session_logo_set(session.get(), 1, 1, 1, nullptr, 10, nullptr) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_session_logo_remove(nullptr, 1, 1, 1) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_session_logo_remove(session.get(), 1, 1, 65536) == QVN_STATUS_INVALID_ARGUMENT);
    qvn_logo_info info{};
    CHECK(qvn_logo_get_info(nullptr, &info) == QVN_STATUS_INVALID_ARGUMENT);
}

TEST_CASE("A logo record is refused for a structure smaller than its first version and written for one of the full size", "[cabi][session][logo]")
{
    const auto session = open_handle(new_state());
    const auto image = logo_image(64);
    REQUIRE(qvn_session_logo_set(session.get(), 1, 1, 1, image.data(), image.size(), nullptr) == QVN_STATUS_OK);
    qvn_logo* logo = nullptr;
    REQUIRE(qvn_session_logo_get(session.get(), 1, 1, 1, &logo) == QVN_STATUS_OK);

    qvn_logo_info small{};
    small.struct_size = 4;
    CHECK(qvn_logo_get_info(logo, &small) == QVN_STATUS_INVALID_ARGUMENT);
    qvn_logo_info exact{};
    exact.struct_size = sizeof exact;
    CHECK(qvn_logo_get_info(logo, &exact) == QVN_STATUS_OK);
    qvn_logo_destroy(logo);
}

TEST_CASE("The plans of a session are a snapshot with the countries and the systems of each", "[cabi][session][plans]")
{
    const auto session = open_handle(new_state());
    qvn_plans* plans = nullptr;

    REQUIRE(qvn_session_plans_info(session.get(), &plans) == QVN_STATUS_OK);

    REQUIRE(qvn_plans_count(plans) > 0);
    for (std::uint64_t index = 0; index < qvn_plans_count(plans); ++index) {
        qvn_plan_info info{};
        info.struct_size = sizeof info;
        REQUIRE(qvn_plans_get(plans, index, &info) == QVN_STATUS_OK);
        CHECK(std::string(info.name).size() > 0);
        CHECK(std::string(info.title).size() > 0);
        CHECK(info.carriers > 0);
        CHECK(info.system_count > 0);
        CHECK(info.estimated_seconds >= 1);
        for (std::uint32_t system = 0; system < info.system_count; ++system) { CHECK(qvn_plans_system(plans, index, system) != nullptr); }
        for (std::uint32_t country = 0; country < info.country_count; ++country) { CHECK(std::string(qvn_plans_country(plans, index, country)).size() == 2); }
        CHECK(qvn_plans_system(plans, index, info.system_count) == nullptr);
        CHECK(qvn_plans_country(plans, index, info.country_count) == nullptr);
    }
    qvn_plan_info past{};
    past.struct_size = sizeof past;
    CHECK(qvn_plans_get(plans, qvn_plans_count(plans), &past) == QVN_STATUS_INVALID_ARGUMENT);
    qvn_plan_info small{};
    small.struct_size = 4;
    CHECK(qvn_plans_get(plans, 0, &small) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_plans_get(nullptr, 0, &past) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_plans_country(nullptr, 0, 0) == nullptr);
    CHECK(qvn_plans_system(plans, qvn_plans_count(plans), 0) == nullptr);
    qvn_plans_destroy(plans);
    qvn_plans_destroy(nullptr);
    CHECK(qvn_session_plans_info(nullptr, &plans) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_session_plans_info(session.get(), nullptr) == QVN_STATUS_INVALID_ARGUMENT);
}

TEST_CASE("A channel is found by its identity as a snapshot of one, and an unknown one or a number past 65535 is told apart", "[cabi][session][identity]")
{
    const auto session = open_handle(new_state(), three_channels());
    qvn_channels* found = reinterpret_cast<qvn_channels*>(1);

    REQUIRE(qvn_session_find_channel(session.get(), 1, 1, 2, &found) == QVN_STATUS_OK);
    REQUIRE(qvn_channels_count(found) == 1);
    qvn_channel channel{};
    channel.struct_size = sizeof channel;
    REQUIRE(qvn_channels_get(found, 0, &channel) == QVN_STATUS_OK);
    CHECK(channel.number == 12);
    CHECK(channel.service == 2);
    qvn_channels_destroy(found);

    CHECK(qvn_session_find_channel(session.get(), 1, 1, 99, &found) == QVN_STATUS_UNKNOWN_CHANNEL);
    CHECK(found == nullptr);
    CHECK(qvn_session_find_channel(session.get(), 65536, 1, 2, &found) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_session_find_channel(session.get(), 1, 1, 2, nullptr) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_session_find_channel(nullptr, 1, 1, 2, &found) == QVN_STATUS_INVALID_ARGUMENT);
}

TEST_CASE("The events of a window of the guide are a snapshot, and a window or a channel the library refuses is told by its status", "[cabi][session][guide][window]")
{
    const auto session = open_handle(new_state(), three_channels());
    qvn_guide_events* events = reinterpret_cast<qvn_guide_events*>(1);
    const int64_t from = 1'800'000'000;

    REQUIRE(qvn_session_guide_window(session.get(), 3, from, from + 3600, &events) == QVN_STATUS_OK);
    CHECK(qvn_guide_events_count(events) == 0);
    qvn_guide_event event{};
    event.struct_size = sizeof event;
    CHECK(qvn_guide_events_get(events, 0, &event) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_guide_events_genre(events, 0, 0) == nullptr);
    qvn_guide_rating rating{};
    rating.struct_size = sizeof rating;
    CHECK(qvn_guide_events_rating(events, 0, 0, &rating) == QVN_STATUS_INVALID_ARGUMENT);
    qvn_guide_events_destroy(events);
    qvn_guide_events_destroy(nullptr);

    CHECK(qvn_session_guide_window(session.get(), 3, from, from, &events) == QVN_STATUS_INVALID_GUIDE_WINDOW);
    CHECK(events == nullptr);
    CHECK(qvn_session_guide_window(session.get(), 3, from, from - 1, &events) == QVN_STATUS_INVALID_GUIDE_WINDOW);
    CHECK(qvn_session_guide_window(session.get(), 3, from, from + 14 * 86400 + 1, &events) == QVN_STATUS_INVALID_GUIDE_WINDOW);
    CHECK(qvn_session_guide_window(session.get(), 999, from, from + 60, &events) == QVN_STATUS_UNKNOWN_CHANNEL);
    CHECK(qvn_session_guide_window(session.get(), 3, from, from + 14 * 86400, &events) == QVN_STATUS_OK);
    qvn_guide_events_destroy(events);
    constexpr int64_t lowest = (std::numeric_limits<int64_t>::min)();
    constexpr int64_t highest = (std::numeric_limits<int64_t>::max)();
    using Span = std::pair<int64_t, int64_t>;
    for (const auto& [begin, end] : std::initializer_list<Span>{Span{lowest, highest}, Span{lowest + 1, highest}, Span{lowest, 0}, Span{-1, highest}, Span{0, highest}}) {
        INFO("from " << begin << " to " << end);
        events = reinterpret_cast<qvn_guide_events*>(1);
        CHECK(qvn_session_guide_window(session.get(), 3, begin, end, &events) == QVN_STATUS_INVALID_GUIDE_WINDOW);
        CHECK(events == nullptr);
    }
    CHECK(qvn_session_guide_window(session.get(), 3, highest, lowest, &events) == QVN_STATUS_INVALID_GUIDE_WINDOW);
    CHECK(qvn_session_guide_window(session.get(), 3, highest, highest, &events) == QVN_STATUS_INVALID_GUIDE_WINDOW);
    REQUIRE(qvn_session_guide_window(session.get(), 3, highest - 1, highest, &events) == QVN_STATUS_OK);
    CHECK(qvn_guide_events_count(events) == 0);
    qvn_guide_events_destroy(events);
    CHECK(qvn_session_guide_window(nullptr, 3, from, from + 60, &events) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_session_guide_window(session.get(), 3, from, from + 60, nullptr) == QVN_STATUS_INVALID_ARGUMENT);
}

TEST_CASE("A carrier is checked and written in its full spelling, and a text outside the grammar is refused", "[cabi][session][carrier]")
{
    qvn_text* canonical = reinterpret_cast<qvn_text*>(1);
    uint64_t hertz = 0;

    REQUIRE(qvn_carrier_parse("546000000", &canonical, &hertz) == QVN_STATUS_OK);
    CHECK(std::string(qvn_text_data(canonical)) == "t:546000000:8000000");
    CHECK(hertz == 546'000'000);
    qvn_text_destroy(canonical);
    for (const char* bad : {"", "abc", "0", "t:", "t:546000000:9000000", "546000000 ", "-546000000", "x:546000000"}) {
        INFO(bad);
        canonical = reinterpret_cast<qvn_text*>(1);
        hertz = 777;
        CHECK(qvn_carrier_parse(bad, &canonical, &hertz) == QVN_STATUS_INVALID_CARRIER);
        CHECK(canonical == nullptr);
        CHECK(hertz == 0);
    }
    CHECK(qvn_carrier_parse(nullptr, &canonical, &hertz) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_carrier_parse("546000000", nullptr, nullptr) == QVN_STATUS_OK);
}

TEST_CASE("A logo is read while another thread replaces it, and a snapshot taken stays whole", "[cabi][session][logo][concurrency]")
{
    const auto session = open_handle(new_state());
    const auto first = logo_image(400);
    const auto second = jpeg_image(500);
    REQUIRE(qvn_session_logo_set(session.get(), 1, 2, 3, first.data(), first.size(), nullptr) == QVN_STATUS_OK);
    std::atomic<bool> stop{false};
    std::atomic<int> torn{0};

    std::vector<std::jthread> threads;
    for (int reader = 0; reader < 3; ++reader) {
        threads.emplace_back([&] {
            while (!stop) {
                qvn_logo* logo = nullptr;
                if (qvn_session_logo_get(session.get(), 1, 2, 3, &logo) != QVN_STATUS_OK) { continue; }
                qvn_logo_info info{};
                info.struct_size = sizeof info;
                if (qvn_logo_get_info(logo, &info) == QVN_STATUS_OK) {
                    const std::vector<uint8_t> seen(info.bytes, info.bytes + info.size);
                    if (seen != first && seen != second) { ++torn; }
                }
                qvn_logo_destroy(logo);
            }
        });
    }
    threads.emplace_back([&] {
        for (int round = 0; round < 300; ++round) {
            const auto& image = round % 2 == 0 ? second : first;
            (void)qvn_session_logo_set(session.get(), 1, 2, 3, image.data(), image.size(), nullptr);
        }
        stop = true;
    });
    threads.clear();

    CHECK(torn == 0);
}

TEST_CASE("A channel is opened by its identity, also after a scan renumbered the line-up, and a refusal leaves no handle", "[cabi][session][identity][stream]")
{
    const auto state = new_state();
    {
        const std::scoped_lock lock(state->mutex);
        state->lockable = {546'000'000, 682'000'000};
        state->services = {qvn::application::ScannedService{1, 1, qvn::domain::ServiceId(3), std::nullopt, "Rete"}};
    }
    const auto session = open_handle(state, three_channels());
    const auto number_of = [&] {
        qvn_channels* found = nullptr;
        REQUIRE(qvn_session_find_channel(session.get(), 1, 1, 3, &found) == QVN_STATUS_OK);
        qvn_channel channel{};
        channel.struct_size = sizeof channel;
        REQUIRE(qvn_channels_get(found, 0, &channel) == QVN_STATUS_OK);
        qvn_channels_destroy(found);
        return channel.number;
    };
    REQUIRE(number_of() == 40);

    qvn_stream* stream = reinterpret_cast<qvn_stream*>(1);
    REQUIRE(qvn_session_open_channel_by_identity(session.get(), 1, 1, 3, nullptr, &stream) == QVN_STATUS_OK);
    REQUIRE(stream != nullptr);
    qvn_stream_destroy(stream);

    REQUIRE(qvn_session_start_scan(session.get(), "one") == QVN_STATUS_OK);
    REQUIRE(qvn::testing::eventually([&] {
        qvn_scan_report* report = nullptr;
        qvn_scan_status status{};
        status.struct_size = sizeof status;
        const bool ended = qvn_session_scan_status(session.get(), &report) == QVN_STATUS_OK && qvn_scan_report_status(report, &status) == QVN_STATUS_OK &&
            status.outcome != QVN_SCAN_NONE;
        qvn_scan_report_destroy(report);
        return ended;
    }));
    CHECK(number_of() != 40);
    CHECK(qvn_session_open_channel(session.get(), 40, &stream) == QVN_STATUS_UNKNOWN_CHANNEL);
    CHECK(stream == nullptr);
    REQUIRE(qvn_session_open_channel_by_identity(session.get(), 1, 1, 3, nullptr, &stream) == QVN_STATUS_OK);
    REQUIRE(stream != nullptr);
    qvn_stream_destroy(stream);

    stream = reinterpret_cast<qvn_stream*>(1);
    CHECK(qvn_session_open_channel_by_identity(session.get(), 1, 1, 99, nullptr, &stream) == QVN_STATUS_UNKNOWN_CHANNEL);
    CHECK(stream == nullptr);
    using Triple = std::tuple<uint32_t, uint32_t, uint32_t>;
    const std::vector<Triple> past_the_range{Triple{65536, 1, 3}, Triple{1, 65536, 3}, Triple{1, 1, 65536}, Triple{0xFFFFFFFFu, 1, 3}};
    for (const auto& [network, transport, service] : past_the_range) {
        stream = reinterpret_cast<qvn_stream*>(1);
        CHECK(qvn_session_open_channel_by_identity(session.get(), network, transport, service, nullptr, &stream) == QVN_STATUS_INVALID_ARGUMENT);
        CHECK(stream == nullptr);
    }
    CHECK(qvn_session_open_channel_by_identity(nullptr, 1, 1, 3, nullptr, &stream) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_session_open_channel_by_identity(session.get(), 1, 1, 3, nullptr, nullptr) == QVN_STATUS_INVALID_ARGUMENT);

    qvn_open_options options{};
    REQUIRE(qvn_open_options_init(&options) == QVN_STATUS_OK);
    qvn_component_selector selector{};
    selector.struct_size = sizeof selector;
    selector.kind = 999;
    options.selectors = &selector;
    options.selector_count = 1;
    stream = reinterpret_cast<qvn_stream*>(1);
    CHECK(qvn_session_open_channel_by_identity(session.get(), 1, 1, 3, &options, &stream) == QVN_STATUS_INVALID_COMPONENT_SELECTION);
    CHECK(stream == nullptr);
    selector.kind = QVN_COMPONENT_AUDIO;
    REQUIRE(qvn_session_open_channel_by_identity(session.get(), 1, 1, 3, &options, &stream) == QVN_STATUS_OK);
    qvn_stream_destroy(stream);
    options.struct_size = 4;
    CHECK(qvn_session_open_channel_by_identity(session.get(), 1, 1, 3, &options, &stream) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(stream == nullptr);
    CHECK(state->publishing.load() == nullptr);
}