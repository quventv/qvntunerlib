#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "fixtures.hpp"

using namespace std::chrono_literals;
using qvn::cabi::testing::open_handle;
using qvn::cabi::testing::three_channels;

namespace {

constexpr std::size_t packet = QVN_TRANSPORT_PACKET_SIZE;

using StreamHandle = std::unique_ptr<qvn_stream, decltype(&qvn_stream_destroy)>;

template <typename Condition>
bool within_two_seconds(Condition condition)
{
    const auto until = std::chrono::steady_clock::now() + 2s;
    while (!condition() && std::chrono::steady_clock::now() < until) { std::this_thread::sleep_for(2ms); }
    return condition();
}

StreamHandle open_stream(qvn_session* session, std::uint32_t number)
{
    qvn_stream* stream = nullptr;
    REQUIRE(qvn_session_open_channel(session, number, &stream) == QVN_STATUS_OK);
    return StreamHandle(stream, &qvn_stream_destroy);
}

} // namespace

TEST_CASE("A viewer reads the bytes of its channel, an empty wait says idle, and leaving gives the tuner back", "[cabi][stream]")
{
    const auto state = std::make_shared<qvn::testing::FakeBackendState>();
    const auto session = open_handle(state, three_channels());
    {
        const auto stream = open_stream(session.get(), 3);
        REQUIRE(within_two_seconds([&] { return state->publishing.load() != nullptr; }));
        const std::vector<std::uint8_t> bytes{1, 2, 3};
        state->publishing.load()->publish(bytes);
        std::array<std::uint8_t, 2 * packet> buffer{};
        std::uint64_t written = 99;
        std::uint32_t end = 99;

        REQUIRE(qvn_stream_read(stream.get(), buffer.data(), buffer.size(), 1000, &written, &end) == QVN_STATUS_OK);

        CHECK(written == 3);
        CHECK(end == QVN_STREAM_OPEN);
        CHECK(buffer[2] == 3);
        REQUIRE(qvn_stream_read(stream.get(), buffer.data(), buffer.size(), 10, &written, &end) == QVN_STATUS_OK);
        CHECK(written == 0);
        CHECK(end == QVN_STREAM_IDLE);
    }
    CHECK(state->publishing.load() == nullptr);
}

TEST_CASE("The end of the source is final and says so", "[cabi][stream]")
{
    const auto state = std::make_shared<qvn::testing::FakeBackendState>();
    const auto session = open_handle(state, three_channels());
    const auto stream = open_stream(session.get(), 3);
    REQUIRE(within_two_seconds([&] { return state->publishing.load() != nullptr; }));
    std::array<std::uint8_t, packet> buffer{};
    std::uint64_t written = 99;
    std::uint32_t end = 99;

    state->publishing.load()->close();

    REQUIRE(qvn_stream_read(stream.get(), buffer.data(), buffer.size(), 1000, &written, &end) == QVN_STATUS_OK);
    CHECK(written == 0);
    CHECK(end == QVN_STREAM_SOURCE_ENDED);
}

TEST_CASE("A read with no wait returns at once, idle when nothing is there and with the bytes once they are", "[cabi][stream]")
{
    const auto state = std::make_shared<qvn::testing::FakeBackendState>();
    const auto session = open_handle(state, three_channels());
    const auto stream = open_stream(session.get(), 3);
    REQUIRE(within_two_seconds([&] { return state->publishing.load() != nullptr; }));
    std::array<std::uint8_t, packet> buffer{};
    std::uint64_t written = 99;
    std::uint32_t end = 99;

    const auto began = std::chrono::steady_clock::now();
    REQUIRE(qvn_stream_read(stream.get(), buffer.data(), buffer.size(), 0, &written, &end) == QVN_STATUS_OK);

    CHECK(std::chrono::steady_clock::now() - began < 1s);
    CHECK(written == 0);
    CHECK(end == QVN_STREAM_IDLE);
    const std::vector<std::uint8_t> bytes{1, 2, 3};
    state->publishing.load()->publish(bytes);
    const auto until = std::chrono::steady_clock::now() + 2s;
    qvn_status status = QVN_STATUS_OK;
    do {
        status = qvn_stream_read(stream.get(), buffer.data(), buffer.size(), 0, &written, &end);
        if (status != QVN_STATUS_OK || written != 0) { break; }
        std::this_thread::sleep_for(2ms);
    } while (std::chrono::steady_clock::now() < until);

    CHECK(status == QVN_STATUS_OK);
    CHECK(written == 3);
    CHECK(end == QVN_STREAM_OPEN);
    CHECK(std::vector<std::uint8_t>(buffer.begin(), buffer.begin() + 3) == bytes);
}

TEST_CASE("A read that may wait as long as a read can returns when the source ends", "[cabi][stream]")
{
    const auto state = std::make_shared<qvn::testing::FakeBackendState>();
    const auto session = open_handle(state, three_channels());
    const auto stream = open_stream(session.get(), 3);
    REQUIRE(within_two_seconds([&] { return state->publishing.load() != nullptr; }));
    auto* const source = state->publishing.load();
    std::array<std::uint8_t, packet> buffer{};
    std::uint64_t written = 99;
    std::uint32_t end = 99;
    const auto began = std::chrono::steady_clock::now();
    const std::jthread closer([source] {
        std::this_thread::sleep_for(100ms);
        source->close();
    });

    REQUIRE(qvn_stream_read(stream.get(), buffer.data(), buffer.size(), std::numeric_limits<std::uint32_t>::max(), &written, &end) == QVN_STATUS_OK);

    CHECK(std::chrono::steady_clock::now() - began < 5s);
    CHECK(written == 0);
    CHECK(end == QVN_STREAM_SOURCE_ENDED);
}

TEST_CASE("A stream that outlives its session ends, can be read and is destroyed on its own", "[cabi][stream]")
{
    const auto state = std::make_shared<qvn::testing::FakeBackendState>();
    auto session = open_handle(state, three_channels());
    const auto stream = open_stream(session.get(), 3);
    std::array<std::uint8_t, packet> buffer{};
    std::uint64_t written = 99;
    std::uint32_t end = 99;

    session.reset();

    REQUIRE(qvn_stream_read(stream.get(), buffer.data(), buffer.size(), 10, &written, &end) == QVN_STATUS_OK);
    CHECK(written == 0);
    CHECK(end == QVN_STREAM_SOURCE_ENDED);
    CHECK(state->publishing.load() == nullptr);
}

TEST_CASE("A buffer smaller than a transport packet and a null argument are refused and leave the outputs clean", "[cabi][stream][arguments]")
{
    const auto state = std::make_shared<qvn::testing::FakeBackendState>();
    const auto session = open_handle(state, three_channels());
    const auto stream = open_stream(session.get(), 3);
    std::array<std::uint8_t, packet> buffer{};
    std::uint64_t written = 99;
    std::uint32_t end = 99;

    CHECK(qvn_stream_read(stream.get(), buffer.data(), packet - 1, 10, &written, &end) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(written == 0);
    CHECK(end == QVN_STREAM_OPEN);
    CHECK(qvn_stream_read(nullptr, buffer.data(), buffer.size(), 10, &written, &end) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_stream_read(stream.get(), nullptr, buffer.size(), 10, &written, &end) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_stream_read(stream.get(), buffer.data(), buffer.size(), 10, nullptr, &end) == QVN_STATUS_INVALID_ARGUMENT);
    CHECK(qvn_stream_read(stream.get(), buffer.data(), buffer.size(), 10, &written, nullptr) == QVN_STATUS_INVALID_ARGUMENT);
    qvn_stream_destroy(nullptr);
}