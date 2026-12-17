#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <span>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "../support/precondition_trap.hpp"
#include "../support/present.hpp"
#include "../support/recording_diagnostics.hpp"
#include "application/teletext/teletext_decoder.hpp"
#include "application/transport_aligner.hpp"
#include "teletext_service_stream.hpp"

using namespace qvn;
using namespace qvn::application::teletext;
using qvn::application::TransportAligner;

namespace {

/// @brief A sequence of bytes.
using Bytes = std::vector<std::uint8_t>;

/// @brief Makes a transport packet whose second byte tells which it is.
/// @param number The second byte.
/// @return The packet.
Bytes packet(std::uint8_t number)
{
    Bytes bytes(188, 0x00);
    bytes[0] = 0x47;
    bytes[1] = number;
    return bytes;
}

/// @brief Collects the packets an aligner hands over.
struct Taken {
    /// @brief Keeps a packet.
    /// @param found The packet.
    void operator()(std::span<const std::uint8_t> found) { packets.emplace_back(found.begin(), found.end()); }

    /// @brief The packets handed over, in order.
    std::vector<Bytes> packets;
};

/// @brief Joins byte sequences.
/// @param parts The sequences, in order.
/// @return The bytes of all of them.
Bytes joined(std::initializer_list<Bytes> parts)
{
    Bytes all;
    for (const auto& each : parts) { all.insert(all.end(), each.begin(), each.end()); }
    return all;
}

/// @brief The packet identifier of the service the decoder follows.
constexpr std::uint16_t teletext_pid = 0x0150;

/// @brief Makes the stream of a teletext service.
/// @param pid The packet identifier the service travels on.
/// @return The stream.
Bytes service_stream(std::uint16_t pid = teletext_pid)
{
    return testing::service_stream(pid);
}

} // namespace

TEST_CASE("Packets that arrive aligned are all handed over at once", "[teletext][aligner]")
{
    TransportAligner aligner;
    Taken taken;

    aligner.feed(joined({packet(1), packet(2), packet(3)}), taken);

    REQUIRE(taken.packets.size() == 3);
    CHECK(taken.packets[0] == packet(1));
    CHECK(taken.packets[2] == packet(3));
    CHECK(aligner.skipped_bytes() == 0);
}

TEST_CASE("Once in sync a whole packet is handed over without waiting for the byte after it", "[teletext][aligner]")
{
    TransportAligner aligner;
    Taken taken;

    aligner.feed(joined({packet(1), packet(2)}), taken);
    aligner.feed(packet(3), taken);

    CHECK(taken.packets.size() == 3);
}

TEST_CASE("The stream may be cut anywhere", "[teletext][aligner]")
{
    const auto chunk = GENERATE(1, 2, 7, 100, 187, 188, 189, 376, 1000);
    const auto all = joined({packet(1), packet(2), packet(3), packet(4), packet(5)});
    TransportAligner aligner;
    Taken taken;

    for (std::size_t at = 0; at < all.size(); at += static_cast<std::size_t>(chunk)) {
        aligner.feed(std::span<const std::uint8_t>(all).subspan(at, std::min<std::size_t>(static_cast<std::size_t>(chunk), all.size() - at)), taken);
    }
    aligner.finish(taken);

    REQUIRE(taken.packets.size() == 5);
    for (std::uint8_t number = 1; number <= 5; ++number) { CHECK(taken.packets[number - 1U] == packet(number)); }
    CHECK(aligner.skipped_bytes() == 0);
}

TEST_CASE("Bytes before the first packet and between packets are skipped and counted", "[teletext][aligner]")
{
    TransportAligner aligner;
    Taken taken;

    aligner.feed(joined({Bytes{1, 2, 3}, packet(1), packet(2), Bytes{9, 9}, packet(3), packet(4)}), taken);
    aligner.finish(taken);

    REQUIRE(taken.packets.size() == 4);
    CHECK(taken.packets[1] == packet(2));
    CHECK(taken.packets[2] == packet(3));
    CHECK(aligner.skipped_bytes() == 5);
}

TEST_CASE("A sync byte inside the bytes before a packet is not taken for a packet", "[teletext][aligner]")
{
    TransportAligner aligner;
    Taken taken;
    Bytes noise(10, 0x00);
    noise[4] = 0x47;

    aligner.feed(joined({noise, packet(1), packet(2)}), taken);
    aligner.finish(taken);

    REQUIRE(taken.packets.size() == 2);
    CHECK(taken.packets[0] == packet(1));
    CHECK(aligner.skipped_bytes() == 10);
}

TEST_CASE("After a loss of sync the aligner finds it again", "[teletext][aligner]")
{
    TransportAligner aligner;
    Taken taken;

    aligner.feed(joined({packet(1), packet(2)}), taken);
    aligner.feed(Bytes(50, 0x11), taken);
    aligner.feed(joined({packet(3), packet(4)}), taken);
    aligner.finish(taken);

    REQUIRE(taken.packets.size() == 4);
    CHECK(taken.packets[2] == packet(3));
    CHECK(aligner.skipped_bytes() == 50);
}

TEST_CASE("The end of the stream hands over a whole packet held back and drops a partial one", "[teletext][aligner]")
{
    TransportAligner whole;
    Taken taken;
    whole.feed(packet(1), taken);
    CHECK(taken.packets.empty());
    whole.finish(taken);
    CHECK(taken.packets.size() == 1);
    whole.finish(taken);
    CHECK(taken.packets.size() == 1);

    TransportAligner partial;
    Taken none;
    partial.feed(Bytes(100, 0x47), none);
    partial.finish(none);
    CHECK(none.packets.empty());
}

TEST_CASE("Nothing in, nothing out", "[teletext][aligner]")
{
    TransportAligner aligner;
    Taken taken;

    aligner.feed({}, taken);
    aligner.finish(taken);

    CHECK(taken.packets.empty());
    CHECK(aligner.skipped_bytes() == 0);
}

TEST_CASE("However a stream is cut into reads the aligner hands over the same packets", "[teletext][aligner]")
{
    const Bytes stream = joined({Bytes{0x00, 0x11, 0x22, 0x47, 0x33}, packet(1), packet(2), Bytes{0x00, 0x00, 0x00}, packet(3), packet(4), Bytes{0x47, 0x01}});
    TransportAligner reference;
    Taken expected;
    reference.feed(stream, expected);
    reference.finish(expected);
    const std::size_t step = GENERATE(std::size_t{1}, std::size_t{2}, std::size_t{7}, std::size_t{100}, std::size_t{187}, std::size_t{188},
        std::size_t{189}, std::size_t{190}, std::size_t{376}, std::size_t{377});

    TransportAligner aligner;
    Taken taken;
    for (std::size_t at = 0; at < stream.size(); at += step) {
        aligner.feed(std::span<const std::uint8_t>(stream).subspan(at, (std::min)(step, stream.size() - at)), taken);
    }
    aligner.finish(taken);

    CHECK(taken.packets == expected.packets);
    CHECK(aligner.skipped_bytes() == reference.skipped_bytes());
}

TEST_CASE("A decoder gives the pages of its PID whatever the size of the pieces the stream comes in", "[teletext][decoder]")
{
    const auto chunk = GENERATE(1, 13, 188, 500, 100000);
    testing::RecordingDiagnostics diagnostics;
    TeletextDecoder decoder(teletext_pid, diagnostics);
    const auto all = service_stream();

    for (std::size_t at = 0; at < all.size(); at += static_cast<std::size_t>(chunk)) {
        decoder.feed(std::span<const std::uint8_t>(all).subspan(at, std::min<std::size_t>(static_cast<std::size_t>(chunk), all.size() - at)));
    }
    decoder.flush();

    const auto first = decoder.cache().latest(1, 0x10);
    const auto second = decoder.cache().latest(1, 0x11);
    const TeletextPage& shown = testing::present(first);
    const TeletextPage& next = testing::present(second);
    CHECK(shown.at(0, 8).character == U'F');
    CHECK(shown.at(1, 0).character == U'o');
    CHECK(shown.at(2, 1).character == U'w');
    CHECK(next.at(1, 0).character == U'n');
    CHECK(testing::present(shown.pts()) == 90'000);
    CHECK(testing::present(next.pts()) == 180'000);
    const auto stats = decoder.stats();
    CHECK(stats.assembly.pages == 2);
    CHECK(stats.read.pes_packets == 2);
    CHECK(stats.read.packets == 5);
    CHECK(stats.skipped_bytes == 0);
}

TEST_CASE("Packets of another PID and bytes that start no packet are counted and do not harm the pages", "[teletext][decoder]")
{
    testing::RecordingDiagnostics diagnostics;
    TeletextDecoder decoder(teletext_pid, diagnostics);
    auto all = service_stream();
    const auto other = service_stream(0x0200);
    all.insert(all.begin(), other.begin(), other.end());
    all.insert(all.begin(), 7, 0x00);

    decoder.feed(all);
    decoder.flush();

    CHECK(decoder.cache().keys().size() == 2);
    const auto stats = decoder.stats();
    CHECK(stats.skipped_bytes == 7);
    CHECK(stats.read.foreign_transport_packets == other.size() / 188);
}

TEST_CASE("A decoder refuses a PID of more than 13 bits", "[teletext][decoder]")
{
    testing::RecordingDiagnostics diagnostics;
    const qvn::testing::PreconditionTrap trap;
    CHECK_THROWS_AS(TeletextDecoder(0x2000, diagnostics), qvn::testing::PreconditionViolation);
    CHECK_NOTHROW(TeletextDecoder(0x1FFF, diagnostics));
}

TEST_CASE("The counts of a decoder may be read while it is fed", "[teletext][decoder]")
{
    testing::RecordingDiagnostics diagnostics;
    TeletextDecoder decoder(teletext_pid, diagnostics);
    const auto all = service_stream();
    std::atomic<bool> stop{false};
    std::thread reader([&] {
        while (!stop.load()) { static_cast<void>(decoder.stats()); }
    });

    for (int round = 0; round < 50; ++round) { decoder.feed(all); }
    decoder.flush();
    stop = true;
    reader.join();

    CHECK(decoder.stats().read.pes_packets == 100);
}

TEST_CASE("A decoder warns once for each hundred PES packets it rejects", "[teletext][decoder][diagnostics]")
{
    using application::DiagnosticLevel;
    unsigned counter = 0;
    testing::RecordingDiagnostics diagnostics;
    TeletextDecoder decoder(teletext_pid, diagnostics);
    const testing::TeletextStreamBuilder build;
    const auto spoil = [](std::array<std::uint8_t, 188>& packet) {
        for (std::size_t at = 4; at + 4 <= packet.size(); ++at) {
            if (packet[at] == 0 && packet[at + 1] == 0 && packet[at + 2] == 1 && packet[at + 3] == 0xBD) {
                packet[at + 3] = 0xE0;
                return;
            }
        }
    };
    const auto reject = [&](unsigned count) {
        for (unsigned each = 0; each < count; ++each) {
            auto packets = build.transport(teletext_pid, build.pes({build.unit(1, 1, build.block(1))}), static_cast<std::uint8_t>(counter++ % 16));
            spoil(packets[0]);
            decoder.feed(packets[0]);
        }
    };

    reject(99);
    CHECK(diagnostics.count(DiagnosticLevel::warning, "teletext.decoder") == 0);
    reject(1);
    CHECK(diagnostics.count(DiagnosticLevel::warning, "teletext.decoder") == 1);
    reject(99);
    CHECK(diagnostics.count(DiagnosticLevel::warning, "teletext.decoder") == 1);
    reject(1);
    CHECK(diagnostics.count(DiagnosticLevel::warning, "teletext.decoder") == 2);
}

TEST_CASE("A decoder warns once that its PID is scrambled", "[teletext][decoder][diagnostics]")
{
    using application::DiagnosticLevel;
    testing::RecordingDiagnostics diagnostics;
    TeletextDecoder decoder(teletext_pid, diagnostics);
    const testing::TeletextStreamBuilder build;

    for (std::uint8_t counter = 0; counter < 3; ++counter) {
        auto packets = build.transport(teletext_pid, build.pes({build.unit(1, 1, build.block(1))}), counter);
        packets[0][3] = static_cast<std::uint8_t>(packets[0][3] | 0x80U);
        decoder.feed(packets[0]);
    }

    CHECK(diagnostics.count(DiagnosticLevel::warning, "teletext.decoder") == 1);
    CHECK(decoder.stats().read.scrambled_transport_packets == 3);
}