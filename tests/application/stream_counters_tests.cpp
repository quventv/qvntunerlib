#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <initializer_list>
#include <span>
#include <string>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

#include "application/packet_fan_out.hpp"
#include "application/stream_counters.hpp"

using namespace qvn::application;

namespace {

/// @brief The shape of a transport packet.
struct Shape {
    /// @brief The packet identifier.
    std::uint16_t pid = 0x100;
    /// @brief The continuity counter.
    std::uint8_t counter = 0;
    /// @brief Whether the packet has a payload.
    bool payload = true;
    /// @brief Whether the transport error indicator is set.
    bool error_flag = false;
    /// @brief Whether the adaptation field announces a discontinuity.
    bool discontinuity = false;
};

/// @brief Makes a packet of a shape.
/// @param shape The shape.
/// @return The packet.
std::vector<std::uint8_t> packet(const Shape& shape)
{
    std::vector<std::uint8_t> bytes(188, 0xFF);
    bytes[0] = 0x47;
    bytes[1] = static_cast<std::uint8_t>((shape.error_flag ? 0x80 : 0x00) | ((shape.pid >> 8) & 0x1F));
    bytes[2] = static_cast<std::uint8_t>(shape.pid & 0xFF);
    const std::uint8_t control = shape.discontinuity ? (shape.payload ? 0x30 : 0x20) : (shape.payload ? 0x10 : 0x20);
    bytes[3] = static_cast<std::uint8_t>(control | (shape.counter & 0x0F));
    if (shape.discontinuity || !shape.payload) {
        bytes[4] = shape.payload ? 1 : 183;
        bytes[5] = shape.discontinuity ? 0x80 : 0x00;
    }
    return bytes;
}

/// @brief Makes a stream of packets.
/// @param shapes The shapes of the packets, in order.
/// @return The stream.
std::vector<std::uint8_t> stream_of(const std::vector<Shape>& shapes)
{
    std::vector<std::uint8_t> stream;
    for (const Shape& shape : shapes) {
        const auto one = packet(shape);
        stream.insert(stream.end(), one.begin(), one.end());
    }
    return stream;
}

/// @brief Makes the shapes of packets that carry the counters given.
/// @param values The counters, in order.
/// @param pid The packet identifier.
/// @return The shapes.
std::vector<Shape> counters(std::initializer_list<int> values, std::uint16_t pid = 0x100)
{
    std::vector<Shape> shapes;
    for (const int value : values) { shapes.push_back(Shape{pid, static_cast<std::uint8_t>(value)}); }
    return shapes;
}

/// @brief Counts a stream in one piece.
/// @param stream The stream.
/// @return The counts.
StreamCounts count(const std::vector<std::uint8_t>& stream)
{
    StreamCounters counters;
    counters.feed(stream);
    return counters.counts();
}

} // namespace

TEST_CASE("Every continuity case of the shared cases counts the errors stated", "[counters][contract]")
{
    std::ifstream file(QVN_CONTRACT_DIR "/tunerCases.json");
    const auto shared = nlohmann::json::parse(file).at("continuity");
    REQUIRE(shared.size() >= 5);
    for (const auto& entry : shared) {
        INFO(entry.at("name").get<std::string>());
        std::vector<Shape> shapes;
        for (const int value : entry.at("counters").get<std::vector<int>>()) { shapes.push_back(Shape{0x100, static_cast<std::uint8_t>(value)}); }
        const auto stream = stream_of(shapes);
        const auto counted = count(stream);
        CHECK(counted.continuity_errors == entry.at("errors").get<std::uint64_t>());
        CHECK(counted.bytes == stream.size());
    }
}

TEST_CASE("The first packet of an identifier is never an error whatever its counter", "[counters]")
{
    CHECK(count(stream_of(counters({9}))).continuity_errors == 0);
    CHECK(count(stream_of(counters({9, 1}))).continuity_errors == 1);
}

TEST_CASE("Identifiers are counted apart and interleaving hides nothing", "[counters]")
{
    std::vector<Shape> shapes;
    for (int step = 0; step < 32; ++step) {
        shapes.push_back(Shape{0x100, static_cast<std::uint8_t>(step & 0x0F)});
        shapes.push_back(Shape{0x200, static_cast<std::uint8_t>((step * 2) & 0x0F)});
    }
    // The second identifier steps by two: each later packet errs.
    CHECK(count(stream_of(shapes)).continuity_errors == 31);
}

TEST_CASE("The null identifier, a packet with no payload and a packet with a transport error are never checked", "[counters]")
{
    std::vector<Shape> shapes = counters({0, 5, 9}, 0x1FFF);
    shapes.push_back(Shape{0x100, 3, false});
    shapes.push_back(Shape{0x100, 11, false});
    shapes.push_back(Shape{0x100, 7, true, true});
    shapes.push_back(Shape{0x100, 12, true, true});
    CHECK(count(stream_of(shapes)).continuity_errors == 0);
}

TEST_CASE("A packet with a transport error is counted as flagged, forwarded and left out of the continuity check", "[counters][flagged]")
{
    std::vector<Shape> shapes = counters({0, 1});
    shapes.push_back(Shape{0x100, 9, true, true});
    shapes.push_back(Shape{0x200, 4, true, true});
    shapes.push_back(Shape{0x1FFF, 0, true, true});
    shapes.push_back(Shape{0x100, 2});
    const auto stream = stream_of(shapes);
    const auto counted = count(stream);
    CHECK(counted.flagged_packets == 3);
    CHECK(counted.continuity_errors == 0);
    CHECK(counted.bytes == stream.size());
    CHECK(count(stream_of(counters({0, 1, 2}))).flagged_packets == 0);
}

TEST_CASE("Flagged packets are counted whatever the cut of the stream", "[counters][flagged]")
{
    const auto stream = stream_of({Shape{0x100, 0, true, true}, Shape{0x100, 1}, Shape{0x101, 0, false, true}, Shape{0x100, 2, true, true}});
    for (const std::size_t cut : {std::size_t{1}, std::size_t{187}, std::size_t{189}}) {
        StreamCounters counters;
        for (std::size_t at = 0; at < stream.size(); at += cut) {
            counters.feed(std::span<const std::uint8_t>(stream.data() + at, (std::min)(cut, stream.size() - at)));
        }
        INFO("cut " << cut);
        CHECK(counters.counts().flagged_packets == 3);
    }
}

TEST_CASE("The fan-out counts the flagged packets it publishes and still hands them to its readers", "[counters][fanout][flagged]")
{
    PacketFanOut fan_out(1 << 20);
    const auto reader = fan_out.subscribe();
    const auto stream = stream_of({Shape{0x100, 0}, Shape{0x100, 1, true, true}});
    fan_out.publish(stream);
    CHECK(fan_out.counts().flagged_packets == 1);
    const auto received = reader->read(std::chrono::milliseconds(0));
    REQUIRE(received);
    CHECK(*received == stream);
}

TEST_CASE("A packet that announces a discontinuity may jump, and the one after it follows from it", "[counters]")
{
    std::vector<Shape> shapes = counters({1, 2});
    shapes.push_back(Shape{0x100, 9, true, false, true});
    shapes.push_back(Shape{0x100, 10});
    shapes.push_back(Shape{0x100, 12});
    CHECK(count(stream_of(shapes)).continuity_errors == 1);
}

TEST_CASE("A stream cut anywhere counts as the same stream whole", "[counters]")
{
    const auto stream = stream_of(counters({0, 1, 2, 4, 5, 5, 5, 6, 7}));
    const auto whole = count(stream);
    CHECK(whole.continuity_errors == 2);
    for (const std::size_t cut : {std::size_t{1}, std::size_t{7}, std::size_t{187}, std::size_t{188}, std::size_t{189}, std::size_t{400}}) {
        StreamCounters counters;
        for (std::size_t at = 0; at < stream.size(); at += cut) {
            const std::size_t take = (std::min)(cut, stream.size() - at);
            counters.feed(std::span<const std::uint8_t>(stream.data() + at, take));
        }
        INFO("cut " << cut);
        CHECK(counters.counts().continuity_errors == whole.continuity_errors);
        CHECK(counters.counts().bytes == stream.size());
    }
}

TEST_CASE("Bytes out of step are counted as bytes and skipped, and the packets after them are checked", "[counters]")
{
    auto stream = std::vector<std::uint8_t>{0x00, 0x11, 0x22, 0x33, 0x44};
    const auto packets = stream_of(counters({0, 1, 2, 3, 5}));
    stream.insert(stream.end(), packets.begin(), packets.end());
    const auto counted = count(stream);
    CHECK(counted.bytes == stream.size());
    CHECK(counted.continuity_errors == 1);
}

TEST_CASE("Empty input counts nothing", "[counters]")
{
    StreamCounters counters;
    counters.feed({});
    CHECK(counters.counts().bytes == 0);
    CHECK(counters.counts().continuity_errors == 0);
}

TEST_CASE("The fan-out counts what it publishes and keeps the counts after it closes", "[counters][fanout]")
{
    PacketFanOut fan_out(1 << 20);
    const auto reader = fan_out.subscribe();
    const auto stream = stream_of(counters({0, 1, 3}));
    fan_out.publish(stream);
    CHECK(fan_out.counts().bytes == stream.size());
    CHECK(fan_out.counts().continuity_errors == 1);
    fan_out.close();
    fan_out.publish(stream);
    CHECK(fan_out.counts().bytes == stream.size());
}

TEST_CASE("A thread that reads the counts while another publishes sees counts that only grow", "[counters][fanout]")
{
    PacketFanOut fan_out(1 << 24);
    const auto stream = stream_of(counters({0, 1, 2, 3, 4, 5, 6, 7}));
    std::atomic<bool> done{false};
    std::atomic<bool> only_grew{true};
    std::thread reader([&] {
        std::uint64_t last = 0;
        while (!done.load()) {
            const auto now = fan_out.counts().bytes;
            if (now < last) { only_grew = false; }
            last = now;
        }
    });
    for (int round = 0; round < 200; ++round) { fan_out.publish(stream); }
    done = true;
    reader.join();
    CHECK(only_grew.load());
    CHECK(fan_out.counts().bytes == stream.size() * 200);
}
