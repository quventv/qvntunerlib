#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <numeric>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "../support/eventually.hpp"
#include "allocation_counter.hpp"
#include "application/packet_fan_out.hpp"
#include "domain/transport_packet.hpp"
#include "refusal.hpp"

using namespace qvn::application;
using namespace std::chrono_literals;

namespace {

/// @brief Makes bytes that count up.
/// @param count The number of bytes.
/// @param first The value of the first byte.
/// @return The bytes.
std::vector<std::uint8_t> bytes(std::size_t count, std::uint8_t first = 0)
{
    std::vector<std::uint8_t> made(count);
    std::iota(made.begin(), made.end(), first);
    return made;
}

} // namespace

TEST_CASE("Every reader gets every byte, in order", "[application][fanout]")
{
    PacketFanOut fan_out(1024);
    const auto first = fan_out.subscribe();
    const auto second = fan_out.subscribe();

    fan_out.publish(bytes(188));
    fan_out.publish(bytes(188, 100));

    auto expected = bytes(188);
    const auto tail = bytes(188, 100);
    expected.insert(expected.end(), tail.begin(), tail.end());
    CHECK(first->read(0ms).value() == expected);
    CHECK(second->read(0ms).value() == expected);
}

TEST_CASE("A reader that falls behind is cut off, and the others keep reading", "[application][fanout]")
{
    PacketFanOut fan_out(376);
    const auto slow = fan_out.subscribe();
    const auto quick = fan_out.subscribe();

    fan_out.publish(bytes(188));
    CHECK(quick->read(0ms).value().size() == 188);
    fan_out.publish(bytes(188));
    CHECK(quick->read(0ms).value().size() == 188);
    fan_out.publish(bytes(1));

    CHECK(refusal_of(slow->read(0ms)) == StreamEnd::too_slow);
    CHECK(refusal_of(slow->read(0ms)) == StreamEnd::too_slow);
    CHECK(quick->read(0ms).value().size() == 1);
    CHECK(fan_out.readers() == 1);
}

TEST_CASE("A reader exactly at its capacity is still served", "[application][fanout]")
{
    PacketFanOut fan_out(376);
    const auto reader = fan_out.subscribe();

    fan_out.publish(bytes(188));
    fan_out.publish(bytes(188));

    CHECK(reader->read(0ms).value().size() == 376);
}

TEST_CASE("A reader with nothing to read waits, then reads idle, and the stream stays open", "[application][fanout]")
{
    PacketFanOut fan_out(1024);
    const auto reader = fan_out.subscribe();

    CHECK(refusal_of(reader->read(1ms)) == StreamEnd::idle);
    fan_out.publish(bytes(4));

    CHECK(reader->read(0ms).value().size() == 4);
}

TEST_CASE("Bytes published before the end are read before the end", "[application][fanout]")
{
    PacketFanOut fan_out(1024);
    const auto reader = fan_out.subscribe();
    fan_out.publish(bytes(7));

    fan_out.close();
    fan_out.publish(bytes(9));

    CHECK(reader->read(0ms).value().size() == 7);
    CHECK(refusal_of(reader->read(0ms)) == StreamEnd::source_ended);
    CHECK(refusal_of(fan_out.subscribe()->read(0ms)) == StreamEnd::source_ended);
}

TEST_CASE("A reader that left costs nothing and is forgotten", "[application][fanout]")
{
    PacketFanOut fan_out(8);
    {
        const auto gone = fan_out.subscribe();
    }
    const auto staying = fan_out.subscribe();

    fan_out.publish(bytes(8));

    CHECK(fan_out.readers() == 1);
    CHECK(staying->read(0ms).value().size() == 8);
}

TEST_CASE("A waiting reader wakes when bytes arrive from another thread, and at the end", "[application][fanout]")
{
    PacketFanOut fan_out(1 << 20);
    const auto reader = fan_out.subscribe();
    std::atomic<std::size_t> read{0};
    std::atomic<bool> ended{false};
    {
        std::jthread consumer([&] {
            for (;;) {
                const auto got = reader->read(5000ms);
                if (!got) {
                    ended = got.error() == StreamEnd::source_ended;
                    return;
                }
                read += got->size();
            }
        });
        std::jthread producer([&] {
            for (int round = 0; round < 500; ++round) {
                fan_out.publish(bytes(188));
            }
            fan_out.close();
        });
    }

    CHECK(read == 500 * 188);
    CHECK(ended);
}

TEST_CASE("Every stream end carries a stable code", "[application][fanout]")
{
    CHECK(code_of(StreamEnd::source_ended) == "stream.source_ended");
    CHECK(code_of(StreamEnd::too_slow) == "stream.too_slow");
    CHECK(code_of(StreamEnd::idle) == "stream.idle");
}

TEST_CASE("An already closed source does not attach new readers", "[application][fanout]")
{
    PacketFanOut fan_out(8);
    CHECK_FALSE(fan_out.closed());
    fan_out.close();
    CHECK(fan_out.closed());
    std::vector<std::shared_ptr<PacketFanOut::Reader>> rejected;
    for (int index = 0; index < 20; ++index) {
        rejected.push_back(fan_out.subscribe());
        CHECK(refusal_of(rejected.back()->read(0ms)) == StreamEnd::source_ended);
    }
    CHECK(fan_out.readers() == 0);
}

TEST_CASE("A reader reads into the buffer of the caller and exchanges it for its own", "[application][fanout]")
{
    PacketFanOut fan_out(1024);
    const auto reader = fan_out.subscribe();
    std::vector<std::uint8_t> buffer(10, 0xEE);
    fan_out.publish(bytes(4));

    REQUIRE(reader->read_into(buffer, 0ms));

    CHECK(buffer == bytes(4));
    const auto idle = reader->read_into(buffer, 1ms);
    REQUIRE_FALSE(idle);
    CHECK(idle.error() == StreamEnd::idle);
    CHECK(buffer.empty());
}

TEST_CASE("A reader that reads into the same buffer again makes no allocation once the buffers have grown", "[application][fanout]")
{
    PacketFanOut fan_out(1 << 20);
    const auto reader = fan_out.subscribe();
    std::vector<std::uint8_t> buffer;
    const auto packets = bytes(qvn::domain::transport_packet_size * 8);
    for (int warm = 0; warm < 3; ++warm) {
        fan_out.publish(packets);
        REQUIRE(reader->read_into(buffer, 0ms));
    }

    bool every_read_gave_its_bytes = true;
    std::size_t made = 0;
    {
        const qvn::testing::AllocationCount count;
        for (int round = 0; round < 200; ++round) {
            fan_out.publish(packets);
            every_read_gave_its_bytes = reader->read_into(buffer, 0ms).has_value() && buffer.size() == packets.size() && every_read_gave_its_bytes;
        }
        made = count.made();
    }

    CHECK(every_read_gave_its_bytes);
    CHECK(made == 0);
}

TEST_CASE("Interrupting a reader wakes the read that waits and ends it, after the bytes that came first", "[application][fanout]")
{
    PacketFanOut fan_out(1024);
    const auto reader = fan_out.subscribe();
    std::expected<void, StreamEnd> waited;
    std::vector<std::uint8_t> buffer;
    std::jthread waiting([&] { waited = reader->read_into(buffer, 30s); });
    REQUIRE(qvn::testing::eventually([&] { return fan_out.waiting() == 1; }));

    reader->interrupt();
    waiting.join();

    REQUIRE_FALSE(waited);
    CHECK(waited.error() == StreamEnd::source_ended);
    CHECK(reader->read(0ms).error() == StreamEnd::source_ended);
}

TEST_CASE("Bytes that arrived before an interrupt are handed out first", "[application][fanout]")
{
    PacketFanOut fan_out(1024);
    const auto reader = fan_out.subscribe();
    fan_out.publish(bytes(5));

    reader->interrupt();

    CHECK(reader->read(0ms).value() == bytes(5));
    CHECK(reader->read(0ms).error() == StreamEnd::source_ended);
}