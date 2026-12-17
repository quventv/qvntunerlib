#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>

#include <catch2/catch_test_macros.hpp>

#include "../support/eventually.hpp"
#include "../support/scan_rounds.hpp"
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

/// @brief What a subscription heard.
struct Heard {
    /// @brief How many lease events were heard.
    std::atomic<unsigned> leases{0};
    /// @brief The change the last lease event gave.
    std::atomic<std::uint32_t> change{99};
    /// @brief How many ended events were heard.
    std::atomic<unsigned> ended{0};
};

/// @brief Hears a lease event.
/// @param user The `Heard` of the case.
/// @param event The record.
void on_lease(void* user, uint64_t, const qvn_lease_event* event)
{
    auto& heard = *static_cast<Heard*>(user);
    heard.change = event->change;
    ++heard.leases;
}

/// @brief Hears an ended event.
/// @param user The `Heard` of the case.
void on_ended(void* user, uint64_t, const qvn_ended_event*)
{
    ++static_cast<Heard*>(user)->ended;
}

/// @brief The scans and line-ups heard, in order.
struct Order {
    /// @brief Notes an event.
    /// @param kind `s` for a scan, `l` for a line-up.
    void note(char kind)
    {
        const std::scoped_lock lock(mutex);
        heard.push_back(kind);
    }

    /// @brief Tells whether a line-up was heard after a scan.
    /// @return `true` if one was; otherwise `false`.
    [[nodiscard]] bool scan_then_lineup()
    {
        const std::scoped_lock lock(mutex);
        const auto scan = heard.find('s');
        return scan != std::string::npos && heard.find('l', scan) != std::string::npos;
    }

    /// @brief Counts the scans heard.
    /// @return The count.
    [[nodiscard]] std::size_t scans()
    {
        const std::scoped_lock lock(mutex);
        return static_cast<std::size_t>(std::ranges::count(heard, 's'));
    }

    /// @brief Guards the record.
    std::mutex mutex;
    /// @brief The kinds heard, one letter each, in order.
    std::string heard;
};

/// @brief Notes a scan event in an `Order`.
/// @param user The `Order` of the case.
void on_scan_noted(void* user, uint64_t, const qvn_scan_event*) { static_cast<Order*>(user)->note('s'); }

/// @brief Notes a line-up event in an `Order`.
/// @param user The `Order` of the case.
void on_lineup_noted(void* user, uint64_t, const qvn_lineup_event*) { static_cast<Order*>(user)->note('l'); }

/// @brief Makes callbacks that note the scans and the line-ups.
/// @param order Receives the notes.
/// @return The callbacks.
qvn_event_callbacks scans_and_lineups(Order& order)
{
    qvn_event_callbacks callbacks{};
    callbacks.struct_size = sizeof callbacks;
    callbacks.user = &order;
    callbacks.on_scan = on_scan_noted;
    callbacks.on_lineup = on_lineup_noted;
    return callbacks;
}

} // namespace

TEST_CASE("The health, the tuners and the devices are snapshots that refuse a null argument or a structure that is too small", "[cabi][devices]")
{
    const auto session = open_handle(new_state(), three_channels());
    qvn_health health{};
    health.struct_size = sizeof health;
    REQUIRE(qvn_session_health(session.get(), &health) == QVN_STATUS_OK);
    CHECK(health.lineup == QVN_LINEUP_RESTORED);
    CHECK(health.has_scan_refusal == 0);
    qvn_health small{};
    small.struct_size = 4;
    CHECK(qvn_session_health(session.get(), &small) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_session_health(nullptr, &health) == QVN_STATUS_INVALID_ARGUMENT);

    qvn_tuners* tuners = nullptr;
    REQUIRE(qvn_session_tuners(session.get(), &tuners) == QVN_STATUS_OK);
    REQUIRE(qvn_tuners_count(tuners) >= 1);
    qvn_tuner tuner{};
    tuner.struct_size = sizeof tuner;
    REQUIRE(qvn_tuners_get(tuners, 0, &tuner) == QVN_STATUS_OK);
    CHECK(tuner.use == QVN_TUNER_FREE);
    CHECK(tuner.index == 0);
    CHECK(tuner.flagged_packets == 0);
    // The first version has no room for the new field.
    qvn_tuner first{};
    first.struct_size = offsetof(qvn_tuner, flagged_packets);
    first.flagged_packets = 77;
    REQUIRE(qvn_tuners_get(tuners, 0, &first) == QVN_STATUS_OK);
    CHECK(first.flagged_packets == 77);
    CHECK(qvn_tuners_get(tuners, qvn_tuners_count(tuners), &tuner) == QVN_STATUS_INVALID_ARGUMENT);
    qvn_tuners_destroy(tuners);

    qvn_devices* devices = nullptr;
    REQUIRE(qvn_session_devices(session.get(), &devices) == QVN_STATUS_OK);
    for (std::uint64_t index = 0; index < qvn_devices_count(devices); ++index) {
        qvn_device device{};
        device.struct_size = sizeof device;
        REQUIRE(qvn_devices_get(devices, index, &device) == QVN_STATUS_OK);
        CHECK(device.name != nullptr);
        for (std::uint32_t system = 0; system < device.system_count; ++system) { CHECK(qvn_devices_system(devices, index, system) != nullptr); }
        CHECK(qvn_devices_system(devices, index, device.system_count) == nullptr);
    }
    CHECK(qvn_devices_system(devices, qvn_devices_count(devices), 0) == nullptr);
    qvn_devices_destroy(devices);
    qvn_devices_destroy(nullptr);
}

TEST_CASE("A recording lease is taken, listed, read, released twice without an error and refused when it is opened afterwards", "[cabi][lease]")
{
    const auto session = open_handle(new_state(), three_channels());
    qvn_lease* lease = nullptr;
    REQUIRE(qvn_session_take_recording(session.get(), 12, &lease) == QVN_STATUS_OK);
    qvn_lease_info info{};
    info.struct_size = sizeof info;
    REQUIRE(qvn_lease_get(lease, &info) == QVN_STATUS_OK);
    CHECK(info.channel == 12);
    CHECK(std::string(info.id).size() == 32);

    qvn_leases* leases = nullptr;
    REQUIRE(qvn_session_recording_leases(session.get(), &leases) == QVN_STATUS_OK);
    REQUIRE(qvn_leases_count(leases) == 1);
    qvn_lease_info listed{};
    listed.struct_size = sizeof listed;
    REQUIRE(qvn_leases_get(leases, 0, &listed) == QVN_STATUS_OK);
    CHECK(std::string(listed.id) == std::string(info.id));
    qvn_leases_destroy(leases);

    CHECK(qvn_lease_release(lease) == QVN_STATUS_OK);
    CHECK(qvn_lease_release(lease) == QVN_STATUS_OK);
    qvn_stream* stream = nullptr;
    CHECK(qvn_session_open_recording(session.get(), lease, nullptr, &stream) == QVN_STATUS_LEASE_UNKNOWN);
    CHECK(stream == nullptr);
    qvn_lease_destroy(lease);
    qvn_lease_destroy(nullptr);
    CHECK(qvn_session_take_recording(session.get(), 99, &lease) == QVN_STATUS_UNKNOWN_CHANNEL);
    CHECK(lease == nullptr);
}

TEST_CASE("A subscription hears the lease of its session and the end of the session, and refuses a structure with no function", "[cabi][events]")
{
    Heard heard;
    qvn_event_callbacks callbacks{};
    callbacks.struct_size = sizeof callbacks;
    callbacks.user = &heard;
    callbacks.on_lease = on_lease;
    callbacks.on_ended = on_ended;
    auto session = open_handle(new_state(), three_channels());
    qvn_subscription* subscription = nullptr;
    REQUIRE(qvn_session_subscribe(session.get(), &callbacks, &subscription) == QVN_STATUS_OK);

    qvn_lease* lease = nullptr;
    REQUIRE(qvn_session_take_recording(session.get(), 3, &lease) == QVN_STATUS_OK);
    REQUIRE(qvn::testing::eventually([&] { return heard.leases.load() >= 1; }));
    CHECK(heard.change == QVN_LEASE_CHANGE_TAKEN);
    qvn_lease_destroy(lease);

    qvn_event_callbacks none{};
    none.struct_size = sizeof none;
    qvn_subscription* refused = nullptr;
    CHECK(qvn_session_subscribe(session.get(), &none, &refused) == QVN_STATUS_INVALID_OPTION);
    CHECK(refused == nullptr);
    callbacks.struct_size = 8;
    CHECK(qvn_session_subscribe(session.get(), &callbacks, &refused) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_session_subscribe(session.get(), nullptr, &refused) == QVN_STATUS_INVALID_ARGUMENT);

    session.reset();
    CHECK(qvn::testing::eventually([&] { return heard.ended.load() == 1; }));
    qvn_subscription_destroy(subscription);
    qvn_subscription_destroy(nullptr);
    CHECK(heard.ended == 1);
}

TEST_CASE("The options of a stream pick components, and a selection the interface refuses is refused with its status", "[cabi][components]")
{
    const auto session = open_handle(new_state(), three_channels());
    qvn_open_options options{};
    REQUIRE(qvn_open_options_init(&options) == QVN_STATUS_OK);
    CHECK(options.selector_count == 0);
    CHECK(options.selector_size == sizeof(qvn_component_selector));

    qvn_component_selector selector{};
    selector.struct_size = sizeof selector;
    selector.kind = QVN_COMPONENT_AUDIO;
    selector.language = "ita";
    options.selectors = &selector;
    options.selector_count = 1;
    qvn_stream* stream = nullptr;
    REQUIRE(qvn_session_open_channel_ex(session.get(), 3, &options, &stream) == QVN_STATUS_OK);
    qvn_components* components = nullptr;
    REQUIRE(qvn_stream_components(stream, &components) == QVN_STATUS_OK);
    CHECK(qvn_components_count(components) == 0);
    qvn_components_destroy(components);
    qvn_stream_destroy(stream);

    selector.language = "IT";
    CHECK(qvn_session_open_channel_ex(session.get(), 3, &options, &stream) == QVN_STATUS_INVALID_COMPONENT_SELECTION);
    CHECK(stream == nullptr);
    selector.language = nullptr;
    selector.kind = 999;
    CHECK(qvn_session_open_channel_ex(session.get(), 3, &options, &stream) == QVN_STATUS_INVALID_COMPONENT_SELECTION);
    selector.kind = QVN_COMPONENT_VIDEO;
    selector.has_pid = 1;
    selector.pid = 0x1FFF;
    CHECK(qvn_session_open_channel_ex(session.get(), 3, &options, &stream) == QVN_STATUS_INVALID_COMPONENT_SELECTION);
    selector.has_pid = 0;
    options.selector_count = 17;
    CHECK(qvn_session_open_channel_ex(session.get(), 3, &options, &stream) == QVN_STATUS_INVALID_COMPONENT_SELECTION);
    options.selector_count = 1;
    options.selector_size = 8;
    CHECK(qvn_session_open_channel_ex(session.get(), 3, &options, &stream) == QVN_STATUS_INVALID_ARGUMENT);
    options.selector_size = sizeof selector;
    options.selectors = nullptr;
    CHECK(qvn_session_open_channel_ex(session.get(), 3, &options, &stream) == QVN_STATUS_INVALID_ARGUMENT);
    options.struct_size = 4;
    CHECK(qvn_session_open_channel_ex(session.get(), 3, &options, &stream) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_session_open_channel_ex(session.get(), 3, nullptr, &stream) == QVN_STATUS_OK);
    qvn_stream_destroy(stream);
}

TEST_CASE("The server starts on free ports over the session, refuses a port above 65535 and stops", "[cabi][server]")
{
    const auto session = open_handle(new_state(), three_channels());
    qvn_server_options options{};
    REQUIRE(qvn_server_options_init(&options) == QVN_STATUS_OK);
    CHECK(options.port == 5004);
    CHECK(options.api_port == 5005);
    options.port = 0;
    options.api_port = 0;
    options.token = "0123456789abcdef";
    qvn_server* server = nullptr;
    REQUIRE(qvn_server_start(session.get(), &options, &server) == QVN_STATUS_OK);
    std::uint32_t port = 0;
    std::uint32_t api_port = 0;
    REQUIRE(qvn_server_ports(server, &port, &api_port) == QVN_STATUS_OK);
    CHECK(port != 0);
    CHECK(api_port != 0);
    CHECK(qvn_server_ports(server, nullptr, nullptr) == QVN_STATUS_OK);
    qvn_server_stop(server);
    qvn_server_stop(nullptr);

    options.port = 70000;
    CHECK(qvn_server_start(session.get(), &options, &server) == QVN_STATUS_INVALID_OPTION);
    CHECK(server == nullptr);
    options.port = 0;
    options.token = "short";
    CHECK(qvn_server_start(session.get(), &options, &server) == QVN_STATUS_INVALID_OPTION);
    options.struct_size = 4;
    CHECK(qvn_server_start(session.get(), &options, &server) == QVN_STATUS_INVALID_ARGUMENT);
}

TEST_CASE("Two subscriptions of the C interface hear the scan and then the line-up of a session, and one destroyed leaves the other heard", "[cabi][events][wake]")
{
    const auto state = new_state();
    qvn::testing::ScanRounds rounds(state);
    const auto session = open_handle(state);
    Order leaving;
    Order staying;
    auto leaving_callbacks = scans_and_lineups(leaving);
    auto staying_callbacks = scans_and_lineups(staying);
    qvn_subscription* first = nullptr;
    qvn_subscription* second = nullptr;
    REQUIRE(qvn_session_subscribe(session.get(), &leaving_callbacks, &first) == QVN_STATUS_OK);
    REQUIRE(qvn_session_subscribe(session.get(), &staying_callbacks, &second) == QVN_STATUS_OK);
    const auto start = [&] { REQUIRE(qvn_session_start_scan(session.get(), "one") == QVN_STATUS_OK); };
    REQUIRE(rounds.until_heard(session->session, start, [&] { return leaving.scan_then_lineup() && staying.scan_then_lineup(); }));

    qvn_subscription_destroy(first);
    const auto left_with = leaving.scans();
    const auto heard = staying.scans();
    CHECK(rounds.until_heard(session->session, start, [&] { return staying.scans() > heard; }));
    CHECK(leaving.scans() == left_with);
    qvn_subscription_destroy(second);
}

TEST_CASE("A subscription with only the lagged and the ended function is refused as an invalid option, and a null or a short structure as an invalid argument", "[cabi][events]")
{
    Heard heard;
    const auto session = open_handle(new_state(), three_channels());
    qvn_event_callbacks lifecycle{};
    lifecycle.struct_size = sizeof lifecycle;
    lifecycle.user = &heard;
    lifecycle.on_lagged = [](void*, uint64_t, const qvn_lagged_event*) {};
    lifecycle.on_ended = on_ended;
    qvn_subscription* refused = reinterpret_cast<qvn_subscription*>(&heard);
    CHECK(qvn_session_subscribe(session.get(), &lifecycle, &refused) == QVN_STATUS_INVALID_OPTION);
    CHECK(refused == nullptr);

    lifecycle.on_lagged = nullptr;
    refused = reinterpret_cast<qvn_subscription*>(&heard);
    CHECK(qvn_session_subscribe(session.get(), &lifecycle, &refused) == QVN_STATUS_INVALID_OPTION);
    CHECK(refused == nullptr);

    lifecycle.on_lease = on_lease;
    qvn_subscription* accepted = nullptr;
    REQUIRE(qvn_session_subscribe(session.get(), &lifecycle, &accepted) == QVN_STATUS_OK);
    CHECK(accepted != nullptr);
    qvn_subscription_destroy(accepted);

    lifecycle.struct_size = 8;
    CHECK(qvn_session_subscribe(session.get(), &lifecycle, &refused) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(refused == nullptr);
}