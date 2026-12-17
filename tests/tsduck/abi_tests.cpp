#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <future>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "../support/eventually.hpp"
#include "../support/scratch_path.hpp"
#include "../support/section_crc.hpp"
#include "adapters/native_signal_wire.hpp"
#include "adapters/tsduck/tsduck_c.h"
#include "emulation_file.hpp"

TEST_CASE("The C ABI rejects invalid arguments and names file errors", "[tsduck][abi]")
{
    CHECK(qvn_td_version() == 2);
    CHECK(qvn_td_minor_version() >= 6);
    const auto revision = qvn_td_source_commit();
    REQUIRE(revision.data);
    CHECK(std::string_view(revision.data, static_cast<std::size_t>(revision.size)) == QVN_SOURCE_COMMIT);
    CHECK(qvn_td_tune(nullptr, nullptr) == QVN_TD_FAILED);
    CHECK(qvn_td_tuner_create({nullptr, 1}, 100, 1) == nullptr);
    const char path[] = "qvn-absent-abi-recording.ts";
    auto* tuner = qvn_td_tuner_create({path, sizeof(path) - 1}, 100, 1);
    REQUIRE(tuner != nullptr);
    const qvn_td_carrier invalid{0, 8000000, 0, QVN_TD_TERRESTRIAL, -1, 0, 0};
    CHECK(qvn_td_tune(tuner, &invalid) == QVN_TD_INVALID_REQUEST);
    const qvn_td_carrier valid{474000000, 8000000, 0, QVN_TD_TERRESTRIAL, -1, 0, 0};
    CHECK(qvn_td_tune(tuner, &valid) == QVN_TD_GONE);
    unsigned observations = 0;
    const auto observe = [](void* context, const qvn_td_signal*) noexcept {
        ++*static_cast<unsigned*>(context);
    };
    CHECK(qvn_td_tune_observed(tuner, &invalid, &observations, observe) == QVN_TD_INVALID_REQUEST);
    CHECK(qvn_td_tune_observed(tuner, &valid, &observations, observe) == QVN_TD_GONE);
    CHECK(observations == 0);
    qvn_td_tuner_destroy(tuner);
}

TEST_CASE("Packets that hold no service read as no signal, and an impossible request is refused", "[tsduck][abi]")
{
    const std::array<uint8_t, 188> garbage{};
    const auto count = [](void* context, const qvn_td_service*) { ++*static_cast<int*>(context); };
    int calls = 0;
    CHECK(qvn_td_services_read(garbage.data(), garbage.size(), &calls, count) == QVN_TD_NO_SIGNAL);
    CHECK(qvn_td_services_read(nullptr, 1, &calls, count) == QVN_TD_INVALID_REQUEST);
    CHECK(qvn_td_services_read(garbage.data(), UINT64_MAX, &calls, count) == QVN_TD_INVALID_REQUEST);
    CHECK(calls == 0);
    auto* filter = qvn_td_filter_create(1);
    REQUIRE(filter);
    const auto packets = [](void* context, const uint8_t*, uint64_t) { ++*static_cast<int*>(context); };
    CHECK(qvn_td_filter_read(filter, garbage.data(), garbage.size(), &calls, packets) == QVN_TD_OK);
    CHECK(calls == 0);
    qvn_td_filter_destroy(filter);
}

namespace {

/// @brief Makes a packet that holds a section, with its length and checksum.
/// @param pid The packet identifier.
/// @param section The section without its length and checksum.
/// @param continuity The continuity counter.
/// @return The packet.
std::array<uint8_t, 188> raw_section(uint16_t pid, std::vector<uint8_t> section, uint8_t continuity = 0)
{
    const auto length = section.size() + 1;
    section[1] = static_cast<uint8_t>((section[0] == 0 ? 0xB0 : 0xF0) | (length >> 8));
    section[2] = static_cast<uint8_t>(length);
    const auto crc = qvn::testing::SectionCrc().of(section);
    for (unsigned at = 0; at < 4; ++at) { section.push_back(static_cast<uint8_t>(crc >> (24 - at * 8))); }
    std::array<uint8_t, 188> result{};
    result.fill(0xFF);
    result[0] = 0x47;
    result[1] = static_cast<uint8_t>(0x40 | (pid >> 8));
    result[2] = static_cast<uint8_t>(pid);
    result[3] = static_cast<uint8_t>(0x10 | continuity);
    result[4] = 0;
    std::copy(section.begin(), section.end(), result.begin() + 5);
    return result;
}

/// @brief Makes the packet of a service description that names a service.
/// @param name The bytes of the name.
/// @return The packet.
std::array<uint8_t, 188> described_service(std::vector<uint8_t> name)
{
    const auto size = static_cast<uint8_t>(name.size());
    std::vector<uint8_t> section{0x42, 0, 0, 0, 0xCB, 0xC1, 0, 0,
        0x21, 0x7C, 0xFF, 0x06, 0x0F, 0xFF, 0x80, static_cast<uint8_t>(6 + size),
        0x48, static_cast<uint8_t>(4 + size), 1, 1, 'P', size};
    section.insert(section.end(), name.begin(), name.end());
    return raw_section(0x11, std::move(section));
}

/// @brief Makes the packet of an event that carries a title and the running status the broadcaster states, which is `running` unless told.
/// @param service The service identifier.
/// @param title The bytes of the title.
/// @param continuity The continuity counter.
/// @param running_status The running status.
/// @return The packet.
std::array<uint8_t, 188> announced_event(uint16_t service, std::vector<uint8_t> title, uint8_t continuity, uint8_t running_status = 4)
{
    const auto size = static_cast<uint8_t>(title.size());
    std::vector<uint8_t> section{0x4E, 0, 0, static_cast<uint8_t>(service >> 8), static_cast<uint8_t>(service),
        0xC1, 0, 0, 0, 0xCB, 0x21, 0x7C, 0, 0x4E, 0x12, 0x34, 0x9E, 0x8B,
        0x01, 0x02, 0x03, 0x01, 0, 0, static_cast<uint8_t>(running_status << 5), static_cast<uint8_t>(7 + size),
        0x4D, static_cast<uint8_t>(5 + size), 'i', 't', 'a', size};
    section.insert(section.end(), title.begin(), title.end());
    section.push_back(0);
    return raw_section(0x12, std::move(section), continuity);
}

/// @brief Tells a receiver which registration its context belongs to, so a torn replacement shows.
struct Registration {
    /// @brief The registration.
    unsigned kind;
    /// @brief Counts the calls whose context was of another registration.
    std::atomic<unsigned>* mismatches;
    /// @brief Counts the calls.
    std::atomic<unsigned>* calls;
};

/// @brief Counts a call and checks that its context belongs to the registration it came for.
/// @param kind The registration the call came for.
/// @param raw The context.
void QVN_TD_CALL count_for(unsigned kind, void* raw) noexcept
{
    auto& registration = *static_cast<Registration*>(raw);
    if (registration.kind != kind) { ++*registration.mismatches; }
    ++*registration.calls;
}

} // namespace

TEST_CASE("The DLL sends raw UTC events and borrowed UTF-8 through the decoder callback", "[tsduck][abi]")
{
    /// @brief The last event the decoder sent.
    struct Event {
        /// @brief The network.
        uint16_t network{};
        /// @brief The transport stream.
        uint16_t transport{};
        /// @brief The service.
        uint16_t service{};
        /// @brief The event identifier.
        uint16_t id{};
        /// @brief The start, in seconds.
        int64_t starts{};
        /// @brief The length, in seconds.
        int64_t lasts{};
        /// @brief The title.
        std::string title;
        /// @brief How many events were sent.
        int calls{};
    } received;
    auto* reader = qvn_td_event_reader_create(&received, [](void* raw, const qvn_td_event* event) noexcept {
        auto& out = *static_cast<Event*>(raw);
        try {
            out = {event->network, event->transport, event->service, event->event, event->starts, event->lasts,
                std::string(event->title.data, static_cast<std::size_t>(event->title.size)), out.calls + 1};
        } catch (...) {}
    });
    REQUIRE(reader);
    auto packet = announced_event(1551, {'T', 'V'}, 0);
    CHECK(qvn_td_event_reader_read(reader, packet.data(), packet.size()) == QVN_TD_OK);
    CHECK(received.calls == 1);
    CHECK(received.network == 8572);
    CHECK(received.transport == 203);
    CHECK(received.service == 1551);
    CHECK(received.id == 0x1234);
    CHECK(received.starts == 3723);
    CHECK(received.lasts == 3600);
    CHECK(received.title == "TV");
    packet[3] = 0x11;
    packet[20] ^= 1;
    CHECK(qvn_td_event_reader_read(reader, packet.data(), packet.size()) == QVN_TD_OK);
    CHECK(received.calls == 1);
    qvn_td_event_reader_destroy(reader);
}

TEST_CASE("C ABI validation refuses null arguments, oversized text and partial packets on every entry", "[tsduck][abi]")
{
    const uint8_t bytes[188]{};
    const char path[] = "qvn-absent-abi-recording.ts";
    const qvn_td_text source{path, sizeof(path) - 1};
    const auto svc = [](void*, const qvn_td_service*) noexcept {};
    const auto event = [](void*, const qvn_td_event*) noexcept {};
    const auto packet = [](void*, const uint8_t*, uint64_t) noexcept {};
    const auto signal = [](void*, const qvn_td_signal*) noexcept {};
    const auto ended = [](void*) noexcept {};
    const auto device = [](void*, qvn_td_text, qvn_td_text, const qvn_td_text*, uint64_t, int32_t, int32_t) noexcept {};
    CHECK(qvn_td_tuner_create({path, 1024u * 1024u + 1}, 100, 1) == nullptr);
    CHECK(qvn_td_tuner_create(source, 100, 2) == nullptr);
    CHECK(qvn_td_services(nullptr, nullptr, svc) == QVN_TD_FAILED);
    CHECK(qvn_td_inventory(1, nullptr, nullptr) == QVN_TD_INVALID_REQUEST);
    CHECK(qvn_td_inventory(2, nullptr, device) == QVN_TD_INVALID_REQUEST);
    CHECK(qvn_td_stream_create({nullptr, 1}, 100, 1, nullptr, packet, event, signal, ended) == nullptr);
    CHECK(qvn_td_stream_create(source, 100, 2, nullptr, packet, event, signal, ended) == nullptr);
    CHECK(qvn_td_stream_create(source, 100, 1, nullptr, nullptr, event, signal, ended) == nullptr);
    CHECK(qvn_td_stream_create(source, 100, 1, nullptr, packet, nullptr, signal, ended) == nullptr);
    CHECK(qvn_td_stream_create(source, 100, 1, nullptr, packet, event, nullptr, ended) == nullptr);
    CHECK(qvn_td_stream_create(source, 100, 1, nullptr, packet, event, signal, nullptr) == nullptr);
    CHECK(qvn_td_stream_start(nullptr, nullptr) == QVN_TD_FAILED);
    CHECK(qvn_td_event_reader_create(nullptr, nullptr) == nullptr);
    CHECK(qvn_td_event_reader_read(nullptr, bytes, sizeof(bytes)) == QVN_TD_FAILED);
    CHECK(qvn_td_filter_read(nullptr, bytes, sizeof(bytes), nullptr, packet) == QVN_TD_FAILED);
    CHECK(qvn_td_services_read(bytes, sizeof(bytes), nullptr, nullptr) == QVN_TD_INVALID_REQUEST);
    CHECK(qvn_td_services_read(bytes, sizeof(bytes) - 1, nullptr, svc) == QVN_TD_INVALID_REQUEST);
    CHECK(qvn_td_services_read(bytes, 128u * 1024u * 1024u + 188, nullptr, svc) == QVN_TD_INVALID_REQUEST);

    auto* tuner = qvn_td_tuner_create(source, 100, 1);
    REQUIRE(tuner);
    CHECK(qvn_td_services(tuner, nullptr, nullptr) == QVN_TD_INVALID_REQUEST);
    const qvn_td_carrier impossible{474000000, 8000000, 0, QVN_TD_TERRESTRIAL, 256, 0, 0};
    CHECK(qvn_td_tune(tuner, &impossible) == QVN_TD_INVALID_REQUEST);
    CHECK(qvn_td_last_failure(tuner).size != 0);
    qvn_td_tuner_destroy(tuner);

    auto* stream = qvn_td_stream_create(source, 100, 1, nullptr, packet, event, signal, ended);
    REQUIRE(stream);
    CHECK(qvn_td_stream_start(stream, nullptr) == QVN_TD_INVALID_REQUEST);
    qvn_td_stream_destroy(stream);

    auto* filter = qvn_td_filter_create(1);
    REQUIRE(filter);
    CHECK(qvn_td_filter_read(filter, bytes, sizeof(bytes), nullptr, nullptr) == QVN_TD_INVALID_REQUEST);
    CHECK(qvn_td_filter_read(filter, nullptr, 188, nullptr, packet) == QVN_TD_INVALID_REQUEST);
    CHECK(qvn_td_filter_read(filter, bytes, 187, nullptr, packet) == QVN_TD_INVALID_REQUEST);
    CHECK(qvn_td_filter_read(filter, bytes, 128u * 1024u * 1024u + 188, nullptr, packet) == QVN_TD_INVALID_REQUEST);
    qvn_td_filter_destroy(filter);

    auto* reader = qvn_td_event_reader_create(nullptr, event);
    REQUIRE(reader);
    CHECK(qvn_td_event_reader_read(reader, nullptr, 188) == QVN_TD_INVALID_REQUEST);
    CHECK(qvn_td_event_reader_read(reader, bytes, 187) == QVN_TD_INVALID_REQUEST);
    CHECK(qvn_td_event_reader_read(reader, bytes, 128u * 1024u * 1024u + 188) == QVN_TD_INVALID_REQUEST);
    qvn_td_event_reader_destroy(reader);
}

TEST_CASE("Stopping or destroying a stream waits for the callback to return", "[tsduck][abi]")
{
    using namespace std::chrono_literals;
    qvn::testing::ScratchPaths scratch;
    const auto path = qvn::testing::ScratchPath("qvn-abi", ".ts", scratch).path();
    {
        std::array<uint8_t, 376> bytes{};
        bytes[0] = bytes[188] = 0x47;
        std::ofstream file(path, std::ios::binary);
        file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        REQUIRE(file.good());
    }

    const auto utf8 = path.u8string();
    const std::string source(utf8.begin(), utf8.end());
    const qvn_td_carrier carrier{474000000, 8000000, 0, QVN_TD_TERRESTRIAL, -1, 0, 0};
    for (const bool destroy : {false, true}) {
        /// @brief Holds the first callback until the case lets it go.
        struct Gate {
            /// @brief Set when the callback is entered.
            std::promise<void> entered;
            /// @brief Releases the callback.
            std::shared_future<void> release;
            /// @brief How many ends were told.
            std::atomic<int> ended{0};
            /// @brief Whether the next callback is the first.
            std::atomic<bool> first{true};
            /// @brief Whether the wait for the release timed out.
            std::atomic<bool> timed_out{false};
        };
        std::promise<void> release;
        Gate gate{std::promise<void>{}, release.get_future().share()};
        auto entered = gate.entered.get_future();
        auto* stream = qvn_td_stream_create({source.data(), source.size()}, 100, 1, &gate,
            [](void* context, const uint8_t*, uint64_t) noexcept {
                auto& held = *static_cast<Gate*>(context);
                if (held.first.exchange(false)) {
                    held.entered.set_value();
                    held.timed_out = held.release.wait_for(3s) != std::future_status::ready;
                }
            }, [](void*, const qvn_td_event*) noexcept {}, [](void*, const qvn_td_signal*) noexcept {},
            [](void* context) noexcept { ++static_cast<Gate*>(context)->ended; });
        REQUIRE(stream);
        REQUIRE(qvn_td_stream_start(stream, &carrier) == QVN_TD_OK);
        const auto entered_status = entered.wait_for(2s);
        auto stopping = std::async(std::launch::async, [=] {
            if (destroy) { qvn_td_stream_destroy(stream); }
            else { qvn_td_stream_stop(stream); }
        });
        const auto before_release = stopping.wait_for(50ms);
        release.set_value();
        stopping.get();
        CHECK(entered_status == std::future_status::ready);
        CHECK(before_release == std::future_status::timeout);
        CHECK(gate.ended.load() == 1);
        CHECK_FALSE(gate.timed_out);
        if (!destroy) { qvn_td_stream_destroy(stream); }
    }
}

TEST_CASE("Service decoding refuses corrupt and incomplete sections and preserves broadcast accents", "[tsduck][abi]")
{
    std::vector<std::string> names;
    const auto service = [](void* context, const qvn_td_service* value) noexcept {
        try {
            static_cast<std::vector<std::string>*>(context)->emplace_back(value->name.data,
                static_cast<std::size_t>(value->name.size));
        } catch (...) {}
    };
    const auto valid = described_service({'C', 'i', 't', 't', 0xC1, 'a'});
    auto corrupt = valid;
    corrupt[20] ^= 1;
    CHECK(qvn_td_services_read(corrupt.data(), corrupt.size(), &names, service) == QVN_TD_NO_SIGNAL);
    auto incomplete = valid;
    incomplete[6] = 0xF1;
    incomplete[7] = 0x80;
    CHECK(qvn_td_services_read(incomplete.data(), incomplete.size(), &names, service) == QVN_TD_NO_SIGNAL);
    CHECK(names.empty());
    CHECK(qvn_td_services_read(valid.data(), valid.size(), &names, service) == QVN_TD_OK);
    REQUIRE(names.size() == 1);
    CHECK(names[0] == "Citt\xC3\xA0");
}

TEST_CASE("An invalid encoded title does not discard a following event", "[tsduck][abi]")
{
    std::vector<std::string> titles;
    const auto callback = [](void* context, const qvn_td_event* event) noexcept {
        try {
            static_cast<std::vector<std::string>*>(context)->emplace_back(event->title.data,
                static_cast<std::size_t>(event->title.size));
        } catch (...) {}
    };
    auto* reader = qvn_td_event_reader_create(&titles, callback);
    REQUIRE(reader);
    const auto accented = announced_event(1, {'C', 0xC1, 'e'}, 0);
    const auto invalid = announced_event(2, {0x15, 'a', 0xC3, 0x28, 0xFF, 'b', 0xE2, 0x82}, 1);
    auto incomplete = announced_event(3, {'x'}, 2);
    incomplete[6] = 0xF1;
    incomplete[7] = 0x80;
    const auto after = announced_event(4, {'D','o','p','o'}, 3);
    for (const auto& packet : {accented, invalid, incomplete, after}) {
        CHECK(qvn_td_event_reader_read(reader, packet.data(), packet.size()) == QVN_TD_OK);
    }
    qvn_td_event_reader_destroy(reader);
    REQUIRE(titles.size() == 3);
    CHECK(titles[0] == "C\xC3\xA8");
    CHECK(titles[1].find('a') != std::string::npos);
    CHECK(titles[2] == "Dopo");
}

TEST_CASE("A filter for a missing service emits no packets from a valid programme table", "[tsduck][abi]")
{
    const auto pat = raw_section(0, {0, 0, 0, 0, 0xCB, 0xC1, 0, 0, 0x06, 0x0F, 0xE1, 0x00});
    auto* filter = qvn_td_filter_create(1552);
    REQUIRE(filter);
    int calls = 0;
    CHECK(qvn_td_filter_read(filter, pat.data(), pat.size(), &calls,
        [](void* context, const uint8_t*, uint64_t) noexcept { ++*static_cast<int*>(context); }) == QVN_TD_OK);
    CHECK(calls == 0);
    qvn_td_filter_destroy(filter);
}

TEST_CASE("ABI v2 validates discovery handles and does not invent carrier information for a recording", "[tsduck][abi]")
{
    const char source[] = "qvn-recording-that-does-not-exist.ts";
    auto* tuner = qvn_td_tuner_create({source, sizeof(source) - 1}, 100, QVN_TD_SOURCE_RECORDING);
    REQUIRE(tuner);
    const auto carrier = [](void*, const qvn_td_carrier*) noexcept {};
    CHECK(qvn_td_actual_carrier(nullptr, nullptr, carrier) == QVN_TD_FAILED);
    CHECK(qvn_td_discoveries(nullptr, nullptr, carrier) == QVN_TD_FAILED);
    CHECK(qvn_td_actual_carrier(tuner, nullptr, nullptr) == QVN_TD_INVALID_REQUEST);
    CHECK(qvn_td_discoveries(tuner, nullptr, nullptr) == QVN_TD_INVALID_REQUEST);
    int called = 0;
    const auto count = [](void* p, const qvn_td_carrier*) noexcept { ++*static_cast<int*>(p); };
    CHECK(qvn_td_actual_carrier(tuner, &called, count) == QVN_TD_OK);
    CHECK(qvn_td_discoveries(tuner, &called, count) == QVN_TD_OK);
    CHECK(called == 0);
    qvn_td_tuner_destroy(tuner);
}

TEST_CASE("Recording inventory has no USB identity and clearing a notice receiver is safe", "[tsduck][abi]")
{
    /// @brief What the inventory said of a device.
    struct Identity {
        /// @brief How many devices were listed.
        int calls = 0;
        /// @brief The vendor.
        int32_t vendor = 0;
        /// @brief The product.
        int32_t product = 0;
    } identity;
    CHECK(qvn_td_inventory(QVN_TD_SOURCE_RECORDING, &identity,
        [](void* context, qvn_td_text, qvn_td_text, const qvn_td_text*, uint64_t, int32_t vendor, int32_t product) noexcept {
            auto& seen = *static_cast<Identity*>(context);
            ++seen.calls;
            seen.vendor = vendor;
            seen.product = product;
        }) == QVN_TD_OK);
    CHECK(identity.calls == 1);
    CHECK(identity.vendor == -1);
    CHECK(identity.product == -1);
    int32_t quality_notice = 0;
    CHECK(qvn_td_set_notice_cb(&quality_notice, [](void* context, int32_t notice) noexcept {
        *static_cast<int32_t*>(context) = notice;
    }) == QVN_TD_OK);
    CHECK((quality_notice == QVN_TD_NOTICE_QUALITY_AVAILABLE || quality_notice == QVN_TD_NOTICE_QUALITY_UNAVAILABLE));
    CHECK(qvn_td_set_notice_cb(nullptr, nullptr) == QVN_TD_OK);
}

TEST_CASE("ABI v2 carries NIT discoveries, actual generation and explicit pipe refusals across the DLL", "[tsduck][abi]")
{
    using namespace std::chrono_literals;
    qvn::testing::ScratchPaths scratch;
    const auto recording = qvn::testing::ScratchPath("qvn-abi-t2", ".ts", scratch).path();
    const auto xml = qvn::testing::ScratchPath("qvn-abi-t2", ".xml", scratch).path();
    const auto pat = raw_section(0, {0, 0, 0, 0, 0xCB, 0xC1, 0, 0, 0, 0, 0xE0, 0x10, 0x06, 0x0F, 0xE1, 0x00});
    const auto sdt = described_service({'T','V'});
    std::vector<uint8_t> nit{0x40, 0, 0, 0, 1, 0xC1, 0, 0, 0xF0, 0, 0xF0, 0};
    constexpr uint32_t frequency_units = 54600000;
    for (const uint8_t pipe : {uint8_t(0), uint8_t(1)}) {
        const std::array<uint8_t, 21> transport{
            0, static_cast<uint8_t>(0xCB + pipe), 0x21, 0x7C, 0xF0, 15, 0x7F, 13,
            0x04, pipe, 0, 22, 0x03, 0, 0, 0,
            static_cast<uint8_t>(frequency_units >> 24), static_cast<uint8_t>(frequency_units >> 16),
            static_cast<uint8_t>(frequency_units >> 8), static_cast<uint8_t>(frequency_units), 0
        };
        nit.insert(nit.end(), transport.begin(), transport.end());
    }
    nit[11] = static_cast<uint8_t>(nit.size() - 12);
    const auto network = raw_section(0x10, std::move(nit));
    std::array<uint8_t, 188> null_packet{};
    null_packet.fill(0xFF);
    null_packet[0] = 0x47;
    null_packet[1] = 0x1F;
    null_packet[2] = 0xFF;
    null_packet[3] = 0x10;
    {
        std::ofstream file(recording, std::ios::binary);
        for (const auto& bytes : {pat, sdt, network}) {
            file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        }
        for (int at = 0; at < 100; ++at) {
            file.write(reinterpret_cast<const char*>(null_packet.data()), static_cast<std::streamsize>(null_packet.size()));
        }
        REQUIRE(file.good());
    }
    REQUIRE(qvn::testing::EmulationFile().write(xml, recording));
    auto xml_utf8 = xml.u8string();
    const std::string source(xml_utf8.begin(), xml_utf8.end());
    auto* tuner = qvn_td_tuner_create({source.data(), source.size()}, 500, QVN_TD_SOURCE_DEVICE);
    REQUIRE(tuner);
    const auto destroy = [&] { qvn_td_tuner_destroy(tuner); };
    /// @brief Runs an action when the case ends.
    struct Guard {
        /// @brief The action.
        std::function<void()> action;
        /// @brief Runs the action.
        ~Guard() { action(); }
    } guard{destroy};
    const auto discard = [](void*, const qvn_td_service*) noexcept {};
    const auto capture = [](void* raw, const qvn_td_carrier* value) noexcept {
        try { static_cast<std::vector<qvn_td_carrier>*>(raw)->push_back(*value); } catch (...) {}
    };
    qvn_td_carrier carrier{546000000, 8000000, 0, QVN_TD_TERRESTRIAL, -1, 0, 1};
    qvn::application::SignalBoard board(1);
    auto publication = board.begin_scan(0, 1);
    const auto observe = [](void* context, const qvn_native_signal* value) noexcept {
        static_cast<qvn::application::SignalBoard::ScanPublication*>(context)->publish(qvn::adapters::SignalWire().read(*value));
    };
    REQUIRE(qvn_td_tune_observed(tuner, &carrier, &publication, observe) == QVN_TD_OK);
    REQUIRE(board.read(0));
    CHECK(board.read(0)->locked);
    publication.close();
    CHECK_FALSE(board.read(0));
    CHECK(qvn_td_services(tuner, nullptr, discard) == QVN_TD_PLP_REQUIRED);
    std::vector<qvn_td_carrier> found, actual;
    CHECK(qvn_td_discoveries(tuner, &found, capture) == QVN_TD_OK);
    CHECK(qvn_td_actual_carrier(tuner, &actual, capture) == QVN_TD_OK);
    REQUIRE(found.size() == 2);
    REQUIRE(actual.size() == 1);
    CHECK(found[0].plp == 0);
    CHECK(found[1].plp == 1);
    CHECK(actual[0].second_generation == 1);
    CHECK(actual[0].plp == -1);
    carrier.plp = 0;
    CHECK(qvn_td_tune(tuner, &carrier) == QVN_TD_OK);
    CHECK(qvn_td_services(tuner, nullptr, discard) == QVN_TD_OK);
    carrier.plp = 1;
    CHECK(qvn_td_tune(tuner, &carrier) == QVN_TD_OK);
    CHECK(qvn_td_services(tuner, nullptr, discard) == QVN_TD_PLP_UNSUPPORTED);
}

TEST_CASE("TSDuck ABI 2.1 retains a bounded diagnostic for each native handle", "[tsduck][abi]")
{
    auto* filter = qvn_td_filter_create(1);
    REQUIRE(filter);
    CHECK(qvn_td_filter_read(filter, nullptr, 188, nullptr, nullptr) == QVN_TD_INVALID_REQUEST);
    std::array<char, 4> short_text{};
    const auto short_size = qvn_td_last_error(nullptr, nullptr, filter, nullptr, short_text.data(), short_text.size());
    CHECK(short_size == short_text.size());
    CHECK(qvn_td_last_error(nullptr, nullptr, filter, nullptr, nullptr, 0) <= 256);
    CHECK(qvn_td_tuner_create({nullptr, 1}, 1, QVN_TD_SOURCE_DEVICE) == nullptr);
    CHECK(qvn_td_last_error(nullptr, nullptr, nullptr, nullptr, nullptr, 0) > 0);
    CHECK(qvn_td_last_error(nullptr, nullptr, filter, nullptr, nullptr, 0) > 0);
    qvn_td_filter_destroy(filter);
}

TEST_CASE("Stream outcome notices distinguish a stopped replay from a callback failure", "[tsduck][abi][stream-notice]")
{
    using namespace std::chrono_literals;
    qvn::testing::ScratchPaths scratch;
    const auto path = qvn::testing::ScratchPath("qvn-abi-notice", ".ts", scratch).path();
    {
        std::array<uint8_t, 376> bytes{};
        bytes[0] = bytes[188] = 0x47;
        std::ofstream file(path, std::ios::binary);
        file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        REQUIRE(file.good());
    }
    const auto utf8 = path.u8string();
    const std::string source(utf8.begin(), utf8.end());
    const qvn_td_carrier carrier{474000000, 8000000, 0, QVN_TD_TERRESTRIAL, -1, 0, 0};
    /// @brief What the notices of the streams said.
    struct Notices {
        /// @brief How many streams ended.
        std::atomic<int> ended{0};
        /// @brief How many streams failed.
        std::atomic<int> failed{0};
        /// @brief The reason of the last failure.
        std::array<char, 256> reason{};
        /// @brief The size of the reason.
        uint64_t reason_size = 0;
    } notices;
    /// @brief Clears the receiver of the notices when the case ends.
    struct NoticeReset {
        /// @brief Clears the receiver.
        ~NoticeReset() { (void)qvn_td_set_notice_cb(nullptr, nullptr); }
    } reset_notices;
    REQUIRE(qvn_td_set_notice_cb(&notices, [](void* context, int32_t notice) noexcept {
        auto& value = *static_cast<Notices*>(context);
        if (notice == QVN_TD_NOTICE_STREAM_ENDED) { ++value.ended; }
        if (notice == QVN_TD_NOTICE_STREAM_FAILED) {
            value.reason_size = qvn_td_last_error(nullptr, nullptr, nullptr, nullptr, value.reason.data(), value.reason.size());
            ++value.failed;
        }
    }) == QVN_TD_OK);
    for (const bool fail : {false, true}) {
        /// @brief Tells the case that a packet arrived and makes the callback fail when asked.
        struct Gate {
            /// @brief Set when a packet arrived.
            std::promise<void> received;
            /// @brief Whether a packet was seen.
            std::atomic_flag sent{};
            /// @brief Whether the callback throws.
            bool fail;
        };
        Gate gate{std::promise<void>{}, {}, fail};
        auto received = gate.received.get_future();
        auto* stream = qvn_td_stream_create({source.data(), source.size()}, 100, QVN_TD_SOURCE_RECORDING, &gate,
            [](void* context, const uint8_t*, uint64_t) {
                auto& gate = *static_cast<Gate*>(context);
                if (!gate.sent.test_and_set()) { gate.received.set_value(); }
                if (gate.fail) { throw std::runtime_error("test packet callback"); }
            }, [](void*, const qvn_td_event*) noexcept {}, [](void*, const qvn_td_signal*) noexcept {}, [](void*) noexcept {});
        REQUIRE(stream);
        REQUIRE(qvn_td_stream_start(stream, &carrier) == QVN_TD_OK);
        const auto ready = received.wait_for(2s);
        qvn_td_stream_stop(stream);
        qvn_td_stream_destroy(stream);
        REQUIRE(ready == std::future_status::ready);
    }
    CHECK(notices.ended == 1);
    CHECK(notices.failed == 1);
    CHECK(std::string_view(notices.reason.data(), notices.reason_size) == "tuner.failed: test packet callback");
}

TEST_CASE("Clearing a notice recipient waits for an in-flight stream callback", "[tsduck][abi][stream-notice]")
{
    using namespace std::chrono_literals;
    qvn::testing::ScratchPaths scratch;
    const auto path = qvn::testing::ScratchPath("qvn-abi-drain", ".ts", scratch).path();
    {
        std::array<uint8_t, 376> bytes{};
        bytes[0] = bytes[188] = 0x47;
        std::ofstream file(path, std::ios::binary);
        file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        REQUIRE(file.good());
    }
    /// @brief Holds the notice callback until the case lets it go.
    struct Gate {
        /// @brief Set when a packet arrived.
        std::promise<void> received;
        /// @brief Set when the notice callback is entered.
        std::promise<void> entered;
        /// @brief Releases the callback.
        std::shared_future<void> release;
        /// @brief Whether a packet was seen.
        std::atomic_flag sent{};
        /// @brief Whether the wait for the release timed out.
        std::atomic_bool timed_out{false};
    };
    std::promise<void> release;
    Gate gate{std::promise<void>{}, std::promise<void>{}, release.get_future().share()};
    auto received = gate.received.get_future();
    auto entered = gate.entered.get_future();
    REQUIRE(qvn_td_set_notice_cb(&gate, [](void* context, int32_t notice) noexcept {
        if (notice != QVN_TD_NOTICE_STREAM_ENDED) { return; }
        auto& gate = *static_cast<Gate*>(context);
        gate.entered.set_value();
        gate.timed_out = gate.release.wait_for(3s) != std::future_status::ready;
    }) == QVN_TD_OK);
    const auto utf8 = path.u8string();
    const std::string source(utf8.begin(), utf8.end());
    const qvn_td_carrier carrier{474000000, 8000000, 0, QVN_TD_TERRESTRIAL, -1, 0, 0};
    auto* stream = qvn_td_stream_create({source.data(), source.size()}, 100, QVN_TD_SOURCE_RECORDING, &gate,
        [](void* context, const uint8_t*, uint64_t) noexcept {
            auto& gate = *static_cast<Gate*>(context);
            if (!gate.sent.test_and_set()) { gate.received.set_value(); }
        }, [](void*, const qvn_td_event*) noexcept {}, [](void*, const qvn_td_signal*) noexcept {}, [](void*) noexcept {});
    REQUIRE(stream);
    REQUIRE(qvn_td_stream_start(stream, &carrier) == QVN_TD_OK);
    const auto got = received.wait_for(2s);
    auto stopped = std::async(std::launch::async, [stream] { qvn_td_stream_stop(stream); });
    const auto callback_entered = entered.wait_for(2s);
    auto cleared = std::async(std::launch::async, [] { return qvn_td_set_notice_cb(nullptr, nullptr); });
    const auto before_release = cleared.wait_for(100ms);
    release.set_value();
    const auto cleared_status = cleared.wait_for(2s);
    const auto stopped_status = stopped.wait_for(2s);
    CHECK(got == std::future_status::ready);
    CHECK(callback_entered == std::future_status::ready);
    CHECK_FALSE(gate.timed_out);
    CHECK(before_release == std::future_status::timeout);
    REQUIRE(cleared_status == std::future_status::ready);
    CHECK(cleared.get() == QVN_TD_OK);
    REQUIRE(stopped_status == std::future_status::ready);
    stopped.get();
    qvn_td_stream_destroy(stream);
}

TEST_CASE("A notice callback cannot replace itself reentrantly", "[tsduck][abi][stream-notice]")
{
    int32_t result = QVN_TD_OK;
    REQUIRE(qvn_td_set_notice_cb(&result, [](void* context, int32_t) noexcept {
        *static_cast<int32_t*>(context) = qvn_td_set_notice_cb(nullptr, nullptr);
    }) == QVN_TD_OK);
    CHECK(result == QVN_TD_INVALID_REQUEST);
    CHECK(qvn_td_set_notice_cb(nullptr, nullptr) == QVN_TD_OK);
}

TEST_CASE("Clearing the notice recipient with no callback in flight returns at once", "[tsduck][abi][stream-notice]")
{
    using namespace std::chrono_literals;
    int32_t seen = 0;
    REQUIRE(qvn_td_set_notice_cb(&seen, [](void* context, int32_t) noexcept { ++*static_cast<int32_t*>(context); }) == QVN_TD_OK);
    auto cleared = std::async(std::launch::async, [] { return qvn_td_set_notice_cb(nullptr, nullptr); });
    REQUIRE(cleared.wait_for(2s) == std::future_status::ready);
    CHECK(cleared.get() == QVN_TD_OK);
    CHECK(seen == 1);
}

TEST_CASE("Clearing the notice recipient waits for the callback in flight and then returns", "[tsduck][abi][stream-notice]")
{
    using namespace std::chrono_literals;
    /// @brief Holds the notice callback until the case lets it go.
    struct Gate {
        /// @brief Set when the callback is entered.
        std::promise<void> entered;
        /// @brief Releases the callback.
        std::shared_future<void> release;
        /// @brief Whether the callback was entered.
        std::atomic_flag sent{};
        /// @brief Whether the wait for the release timed out.
        std::atomic_bool timed_out{false};
    };
    std::promise<void> release;
    Gate gate{std::promise<void>{}, release.get_future().share()};
    auto entered = gate.entered.get_future();
    auto registering = std::async(std::launch::async, [&gate] {
        return qvn_td_set_notice_cb(&gate, [](void* context, int32_t) noexcept {
            auto& gate = *static_cast<Gate*>(context);
            if (gate.sent.test_and_set()) { return; }
            gate.entered.set_value();
            gate.timed_out = gate.release.wait_for(3s) != std::future_status::ready;
        });
    });
    REQUIRE(entered.wait_for(2s) == std::future_status::ready);
    auto cleared = std::async(std::launch::async, [] { return qvn_td_set_notice_cb(nullptr, nullptr); });
    const auto before_release = cleared.wait_for(100ms);
    release.set_value();
    REQUIRE(cleared.wait_for(2s) == std::future_status::ready);
    REQUIRE(registering.wait_for(2s) == std::future_status::ready);
    CHECK(before_release == std::future_status::timeout);
    CHECK_FALSE(gate.timed_out);
    CHECK(cleared.get() == QVN_TD_OK);
    CHECK(registering.get() == QVN_TD_OK);
}

TEST_CASE("Tuner and stream creation enforce the inclusive lock wait bounds", "[tsduck][abi][wait]")
{
    const char path[] = "qvn-boundary-recording.ts";
    const qvn_td_text source{path, sizeof(path) - 1};
    const auto packets = [](void*, const uint8_t*, uint64_t) noexcept {};
    const auto events = [](void*, const qvn_td_event*) noexcept {};
    const auto signal = [](void*, const qvn_td_signal*) noexcept {};
    const auto ended = [](void*) noexcept {};
    for (const auto wait : {uint32_t{0}, uint32_t{1}, uint32_t{60000}, uint32_t{60001}}) {
        const bool valid = wait == 1 || wait == 60000;
        auto* tuner = qvn_td_tuner_create(source, wait, QVN_TD_SOURCE_RECORDING);
        CHECK((tuner != nullptr) == valid);
        if (!valid) {
            std::array<char, 64> error{};
            const auto length = qvn_td_last_error(nullptr, nullptr, nullptr, nullptr, error.data(), error.size());
            CHECK(std::string_view(error.data(), length) == "tuner.invalid_request");
        }
        qvn_td_tuner_destroy(tuner);
        auto* stream = qvn_td_stream_create(source, wait, QVN_TD_SOURCE_RECORDING, nullptr, packets, events, signal, ended);
        CHECK((stream != nullptr) == valid);
        if (!valid) {
            std::array<char, 64> error{};
            const auto length = qvn_td_last_error(nullptr, nullptr, nullptr, nullptr, error.data(), error.size());
            CHECK(std::string_view(error.data(), length) == "tuner.invalid_request");
        }
        qvn_td_stream_destroy(stream);
    }
}

TEST_CASE("Service descriptions cross the C interface sized, borrowed and bounded", "[tsduck][abi]")
{
    /// @brief What the callback saw of a service.
    struct Seen {
        /// @brief How many services were described.
        int calls{};
        /// @brief The size of the structure.
        uint32_t size{};
        /// @brief The flags.
        uint32_t flags{};
        /// @brief The kind.
        uint8_t kind{};
        /// @brief The service type.
        uint8_t service_type{};
        /// @brief The provider.
        std::string provider;
        /// @brief The number of components.
        uint64_t components{};
    } seen;
    const auto callback = [](void* raw, const qvn_td_service_details* details) noexcept {
        auto& out = *static_cast<Seen*>(raw);
        try {
            ++out.calls;
            out.size = details->size;
            out.flags = details->flags;
            out.kind = details->kind;
            out.service_type = details->service_type;
            out.provider.assign(details->provider.data, static_cast<std::size_t>(details->provider.size));
            out.components = details->component_count;
        } catch (...) {}
    };
    const std::array<uint8_t, 188> garbage{};
    CHECK(qvn_td_describe_services_read(garbage.data(), garbage.size(), &seen, callback) == QVN_TD_NO_SIGNAL);
    CHECK(qvn_td_describe_services_read(nullptr, 1, &seen, callback) == QVN_TD_INVALID_REQUEST);
    CHECK(qvn_td_describe_services_read(garbage.data(), UINT64_MAX, &seen, callback) == QVN_TD_INVALID_REQUEST);
    CHECK(qvn_td_describe_services_read(garbage.data(), garbage.size(), &seen, nullptr) == QVN_TD_INVALID_REQUEST);
    CHECK(seen.calls == 0);

    const auto valid = described_service({'T', 'V'});
    CHECK(qvn_td_describe_services_read(valid.data(), valid.size(), &seen, callback) == QVN_TD_OK);

    REQUIRE(seen.calls == 1);
    CHECK(seen.size == sizeof(qvn_td_service_details));
    CHECK(seen.service_type == 1);
    CHECK(seen.kind == QVN_TD_SERVICE_TELEVISION);
    CHECK(seen.provider == "P");
    CHECK((seen.flags & QVN_TD_SERVICE_HAS_TYPE) != 0);
    CHECK((seen.flags & QVN_TD_SERVICE_SCRAMBLED_KNOWN) != 0);
    CHECK((seen.flags & QVN_TD_SERVICE_SCRAMBLED) == 0);
    CHECK((seen.flags & QVN_TD_SERVICE_PROGRAMME_READ) == 0);
    CHECK(seen.components == 0);
}

TEST_CASE("A tuner that read no services describes none, and its callback is required", "[tsduck][abi]")
{
    const char path[] = "qvn-absent-abi-recording.ts";
    auto* tuner = qvn_td_tuner_create({path, sizeof(path) - 1}, 100, 1);
    REQUIRE(tuner);
    int calls = 0;
    const auto callback = [](void* raw, const qvn_td_service_details*) noexcept { ++*static_cast<int*>(raw); };

    CHECK(qvn_td_describe_services(tuner, &calls, callback) == QVN_TD_OK);
    CHECK(qvn_td_describe_services(tuner, &calls, nullptr) == QVN_TD_INVALID_REQUEST);
    CHECK(qvn_td_describe_services(nullptr, &calls, callback) == QVN_TD_FAILED);
    CHECK(calls == 0);
    qvn_td_tuner_destroy(tuner);
}

TEST_CASE("The event details receiver is set and cleared on a reader and refused on no handle", "[tsduck][abi]")
{
    auto* reader = qvn_td_event_reader_create(nullptr, [](void*, const qvn_td_event*) noexcept {});
    REQUIRE(reader);
    const auto details = [](void*, const qvn_td_event_details*) noexcept {};

    CHECK(qvn_td_event_reader_set_details_cb(reader, nullptr, details) == QVN_TD_OK);
    CHECK(qvn_td_event_reader_set_details_cb(reader, nullptr, nullptr) == QVN_TD_OK);
    CHECK(qvn_td_event_reader_set_details_cb(nullptr, nullptr, details) == QVN_TD_FAILED);
    CHECK(qvn_td_stream_set_details_cb(nullptr, nullptr, details) == QVN_TD_FAILED);
    qvn_td_event_reader_destroy(reader);
}

TEST_CASE("The device topology read refuses a missing or short structure and an ordinal past the inventory", "[tsduck][abi]")
{
    qvn_td_device_topology topology{};
    topology.size = sizeof(topology);
    const auto network = [](void*, qvn_td_text) noexcept {};

    CHECK(qvn_td_device_topology_read(0, nullptr, nullptr, network) == QVN_TD_INVALID_REQUEST);
    CHECK(qvn_td_device_topology_read(0, &topology, nullptr, nullptr) == QVN_TD_INVALID_REQUEST);
    topology.size = 8;
    CHECK(qvn_td_device_topology_read(0, &topology, nullptr, network) == QVN_TD_INVALID_REQUEST);
    topology.size = sizeof(topology);
    CHECK(qvn_td_device_topology_read(UINT64_MAX, &topology, nullptr, network) == QVN_TD_GONE);
}

TEST_CASE("An ordinal no inventory can hold is gone, and one it could hold is asked of the inventory", "[tsduck][abi]")
{
    qvn_td_device_topology topology{};
    topology.size = sizeof(topology);
    const auto network = [](void*, qvn_td_text) noexcept {};

    CHECK(qvn_td_device_topology_read(256, &topology, nullptr, network) == QVN_TD_GONE);
    CHECK(qvn_td_device_topology_read(1ULL << 32, &topology, nullptr, network) == QVN_TD_GONE);
    const auto asked = qvn_td_device_topology_read(255, &topology, nullptr, network);
    CHECK(asked != QVN_TD_INVALID_REQUEST);
    CHECK((asked == QVN_TD_GONE || asked == QVN_TD_FAILED || asked == QVN_TD_OK));
}

TEST_CASE("Event details reach their receiver before the event and carry the long text, genres and ratings", "[tsduck][abi]")
{
    /// @brief What the callbacks saw of an event.
    struct Seen {
        /// @brief The callbacks, in the order they were made.
        std::vector<std::string> order;
        /// @brief The long text.
        std::string text;
        /// @brief The number of genres.
        uint64_t genres = 0;
        /// @brief The country of the first rating.
        std::string country;
        /// @brief The age of the first rating.
        uint8_t rating = 0;
        /// @brief The event identifier.
        uint16_t event = 0;
    } seen;
    auto* reader = qvn_td_event_reader_create(&seen, [](void* raw, const qvn_td_event* event) noexcept {
        try { static_cast<Seen*>(raw)->order.push_back("event " + std::to_string(event->event)); } catch (...) {}
    });
    REQUIRE(reader);
    REQUIRE(qvn_td_event_reader_set_details_cb(reader, &seen, [](void* raw, const qvn_td_event_details* details) noexcept {
        auto& out = *static_cast<Seen*>(raw);
        try {
            out.order.push_back("details");
            out.text.assign(details->extended_description.data, static_cast<std::size_t>(details->extended_description.size));
            out.genres = details->content_count;
            out.event = details->event;
            if (details->rating_count != 0) {
                out.country.assign(details->ratings[0].country);
                out.rating = details->ratings[0].rating;
            }
        } catch (...) {}
    }) == QVN_TD_OK);
    const std::vector<uint8_t> descriptors{
        0x4D, 0x07, 'i', 't', 'a', 0x01, 'T', 0x01, 'D',
        0x4E, 0x0B, 0x00, 'i', 't', 'a', 0x00, 0x05, 'l', 'u', 'n', 'g', 'o',
        0x54, 0x02, 0x13, 0x00,
        0x55, 0x04, 'I', 'T', 'A', 0x05};
    std::vector<uint8_t> section{0x4E, 0, 0, 0x06, 0x0F, 0xC1, 0, 0, 0, 0xCB, 0x21, 0x7C, 0, 0x4E, 0x12, 0x34, 0x9E, 0x8B,
        0x01, 0x02, 0x03, 0x01, 0, 0, 0x80, static_cast<uint8_t>(descriptors.size())};
    section.insert(section.end(), descriptors.begin(), descriptors.end());
    const auto packet = raw_section(0x12, std::move(section));

    CHECK(qvn_td_event_reader_read(reader, packet.data(), packet.size()) == QVN_TD_OK);

    CHECK(seen.order == std::vector<std::string>{"details", "event 4660"});
    CHECK(seen.text == "lungo");
    CHECK(seen.genres == 1);
    CHECK(seen.country == "ITA");
    CHECK(seen.rating == 5);
    CHECK(seen.event == 0x1234);
    qvn_td_event_reader_destroy(reader);
}

TEST_CASE("An event with nothing beyond its title sends no details", "[tsduck][abi]")
{
    unsigned details = 0;
    unsigned events = 0;
    /// @brief Counts the callbacks.
    struct Counts {
        /// @brief The count of details.
        unsigned* details;
        /// @brief The count of events.
        unsigned* events;
    } counts{&details, &events};
    auto* reader = qvn_td_event_reader_create(&counts, [](void* raw, const qvn_td_event*) noexcept { ++*static_cast<Counts*>(raw)->events; });
    REQUIRE(reader);
    REQUIRE(qvn_td_event_reader_set_details_cb(reader, &counts, [](void* raw, const qvn_td_event_details*) noexcept { ++*static_cast<Counts*>(raw)->details; }) == QVN_TD_OK);
    // Status zero is undefined: nothing beyond the title.
    const auto packet = announced_event(1551, {'T', 'V'}, 0, 0);

    CHECK(qvn_td_event_reader_read(reader, packet.data(), packet.size()) == QVN_TD_OK);

    CHECK(events == 1);
    CHECK(details == 0);
    qvn_td_event_reader_destroy(reader);
}

TEST_CASE("An event whose broadcaster states a running status sends it as a detail even with nothing else", "[tsduck][abi]")
{
    std::vector<unsigned> states;
    auto* reader = qvn_td_event_reader_create(&states, [](void*, const qvn_td_event*) noexcept {});
    REQUIRE(reader);
    REQUIRE(qvn_td_event_reader_set_details_cb(reader, &states, [](void* raw, const qvn_td_event_details* sent) noexcept {
        static_cast<std::vector<unsigned>*>(raw)->push_back(sent->running_status);
    }) == QVN_TD_OK);

    // All eight values: zero and the two reserved send nothing.
    for (uint8_t status = 0; status < 8; ++status) {
        const auto packet = announced_event(static_cast<uint16_t>(1551 + status), {'T', 'V'}, status, status);
        CHECK(qvn_td_event_reader_read(reader, packet.data(), packet.size()) == QVN_TD_OK);
    }

    CHECK(states == std::vector<unsigned>{1, 2, 3, 4, 5});
    qvn_td_event_reader_destroy(reader);
}

TEST_CASE("The instant of a time table reaches its receiver, and a reader with none reads on", "[tsduck][abi]")
{
    std::vector<int64_t> instants;
    auto* reader = qvn_td_event_reader_create(nullptr, [](void*, const qvn_td_event*) noexcept {});
    REQUIRE(reader);
    REQUIRE(qvn_td_event_reader_set_time_cb(reader, &instants, [](void* raw, const qvn_td_network_time* time) noexcept {
        try { static_cast<std::vector<int64_t>*>(raw)->push_back(time->utc); } catch (...) {}
    }) == QVN_TD_OK);
    std::array<uint8_t, 188> packet{};
    packet.fill(0xFF);
    const std::array<uint8_t, 13> table{0x47, 0x40, 0x14, 0x10, 0x00, 0x70, 0x70, 0x05, 0xEF, 0xC5, 0x12, 0x00, 0x00};
    std::copy(table.begin(), table.end(), packet.begin());

    CHECK(qvn_td_event_reader_read(reader, packet.data(), packet.size()) == QVN_TD_OK);
    REQUIRE(qvn_td_event_reader_set_time_cb(reader, nullptr, nullptr) == QVN_TD_OK);
    packet[3] = 0x11;
    CHECK(qvn_td_event_reader_read(reader, packet.data(), packet.size()) == QVN_TD_OK);

    REQUIRE(instants.size() == 1);
    CHECK(instants[0] == 1796644800);
    CHECK(qvn_td_event_reader_set_time_cb(nullptr, nullptr, nullptr) == QVN_TD_FAILED);
    CHECK(qvn_td_stream_set_time_cb(nullptr, nullptr, nullptr) == QVN_TD_FAILED);
    qvn_td_event_reader_destroy(reader);
}

TEST_CASE("A receiver replaced while the reader runs is never seen half changed", "[tsduck][abi][threads]")
{
    std::atomic<unsigned> mismatches{0};
    std::atomic<unsigned> first_calls{0};
    std::atomic<unsigned> second_calls{0};
    Registration first{1, &mismatches, &first_calls};
    Registration second{2, &mismatches, &second_calls};
    auto* reader = qvn_td_event_reader_create(nullptr, [](void*, const qvn_td_event*) noexcept {});
    REQUIRE(reader);
    std::atomic<bool> done{false};
    constexpr unsigned reads = 2000;
    std::thread feeding([&] {
        std::array<uint8_t, 188> packet{};
        packet.fill(0xFF);
        const std::array<uint8_t, 13> table{0x47, 0x40, 0x14, 0x10, 0x00, 0x70, 0x70, 0x05, 0xEF, 0xC5, 0x12, 0x00, 0x00};
        std::copy(table.begin(), table.end(), packet.begin());
        for (unsigned each = 0; each < reads; ++each) {
            packet[3] = static_cast<uint8_t>(0x10 | (each & 0x0F));
            static_cast<void>(qvn_td_event_reader_read(reader, packet.data(), packet.size()));
        }
        done = true;
    });
    unsigned replacements = 0;
    while (!done) {
        REQUIRE(qvn_td_event_reader_set_time_cb(reader, &first, [](void* raw, const qvn_td_network_time*) noexcept { count_for(1, raw); }) == QVN_TD_OK);
        REQUIRE(qvn_td_event_reader_set_time_cb(reader, &second, [](void* raw, const qvn_td_network_time*) noexcept { count_for(2, raw); }) == QVN_TD_OK);
        REQUIRE(qvn_td_event_reader_set_time_cb(reader, nullptr, nullptr) == QVN_TD_OK);
        ++replacements;
    }
    feeding.join();

    CHECK(replacements > 0);
    CHECK(mismatches == 0);
    CHECK(first_calls + second_calls <= reads);
    qvn_td_event_reader_destroy(reader);
}

TEST_CASE("Destroying a started stream never calls a receiver that was already freed", "[tsduck][abi][threads]")
{
    using namespace std::chrono_literals;
    qvn::testing::ScratchPaths scratch;
    const auto path = qvn::testing::ScratchPath("qvn-abi-time-destroy", ".ts", scratch).path();
    {
        // Sixteen time tables with running counters loop without a break.
        std::vector<uint8_t> bytes;
        for (unsigned at = 0; at < 16; ++at) {
            std::array<uint8_t, 188> packet{};
            packet.fill(0xFF);
            const std::array<uint8_t, 13> table{0x47, 0x40, 0x14, static_cast<uint8_t>(0x10 | at), 0x00, 0x70, 0x70, 0x05, 0xEF, 0xC5, 0x12, 0x00,
                static_cast<uint8_t>(((at / 10) << 4) | (at % 10))};
            std::copy(table.begin(), table.end(), packet.begin());
            bytes.insert(bytes.end(), packet.begin(), packet.end());
        }
        std::ofstream file(path, std::ios::binary);
        file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        REQUIRE(file.good());
    }
    /// @brief Holds the first time table until the case lets it go.
    struct Gate {
        /// @brief Set when the receiver is entered.
        std::promise<void> entered;
        /// @brief Releases the receiver.
        std::shared_future<void> released;
        /// @brief How many times the receiver was called.
        std::atomic<unsigned> calls{0};
    };
    std::promise<void> release;
    Gate gate{std::promise<void>{}, release.get_future().share()};
    auto entered = gate.entered.get_future();
    const auto utf8 = path.u8string();
    const std::string source(utf8.begin(), utf8.end());
    const qvn_td_carrier carrier{474000000, 8000000, 0, QVN_TD_TERRESTRIAL, -1, 0, 0};
    auto* stream = qvn_td_stream_create({source.data(), source.size()}, 100, QVN_TD_SOURCE_RECORDING, nullptr,
        [](void*, const uint8_t*, uint64_t) noexcept {}, [](void*, const qvn_td_event*) noexcept {}, [](void*, const qvn_td_signal*) noexcept {},
        [](void*) noexcept {});
    REQUIRE(stream);
    REQUIRE(qvn_td_stream_set_details_cb(stream, nullptr, [](void*, const qvn_td_event_details*) noexcept {}) == QVN_TD_OK);
    REQUIRE(qvn_td_stream_set_time_cb(stream, &gate, [](void* raw, const qvn_td_network_time*) noexcept {
        auto& gate = *static_cast<Gate*>(raw);
        if (gate.calls++ == 0) {
            gate.entered.set_value();
            static_cast<void>(gate.released.wait_for(5s));
        }
    }) == QVN_TD_OK);
    REQUIRE(qvn_td_stream_start(stream, &carrier) == QVN_TD_OK);
    REQUIRE(entered.wait_for(2s) == std::future_status::ready);

    // The first table holds the reading thread.
    std::atomic<bool> destroying{false};
    auto destroyed = std::async(std::launch::async, [stream, &destroying] {
        destroying = true;
        qvn_td_stream_destroy(stream);
    });
    REQUIRE(qvn::testing::eventually([&] { return destroying.load(); }, 10s));
    // The destroy cannot return while the reader is held.
    CHECK(destroyed.wait_for(100ms) == std::future_status::timeout);
    release.set_value();

    REQUIRE(destroyed.wait_for(5s) == std::future_status::ready);
    destroyed.get();
    CHECK(gate.calls >= 1);
}