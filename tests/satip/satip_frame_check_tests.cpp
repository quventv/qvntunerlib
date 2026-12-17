#include <chrono>
#include <cstddef>
#include <cstdint>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "../support/recording_diagnostics.hpp"
#include "adapters/satip/satip_frame_check.hpp"

using namespace qvn;
using namespace std::chrono_literals;
using adapters::SatIpFrameCheck;
using Clock = application::DropReport::Clock;

namespace {

/// @brief The instant the cases start at.
constexpr Clock::time_point start{std::chrono::seconds(1000)};
/// @brief The size of a transport packet.
constexpr std::size_t packet = 188;

/// @brief Makes a buffer of whole packets, each with its sync byte.
/// @param count The number of packets.
/// @return The buffer.
std::vector<std::uint8_t> packets(std::size_t count)
{
    std::vector<std::uint8_t> bytes(count * packet, 0xFF);
    for (std::size_t at = 0; at < bytes.size(); at += packet) { bytes[at] = 0x47; }
    return bytes;
}

} // namespace

TEST_CASE("Frames of whole packets with their sync bytes are kept and not counted", "[satip][frames]")
{
    SatIpFrameCheck check;
    const auto one = packets(1);
    const auto seven = packets(7);

    CHECK(check.keeps(one, one.size(), 0));
    CHECK(check.keeps(seven, seven.size(), 0));
    CHECK(check.dropped() == 0);
}

TEST_CASE("A frame that is empty, cut, oversized or out of sync is dropped and counted", "[satip][frames]")
{
    SatIpFrameCheck check;
    const auto three = packets(3);
    auto lost_sync = three;
    lost_sync[0] = 0x00;
    auto lost_second = three;
    lost_second[packet] = 0x00;

    CHECK_FALSE(check.keeps(three, 0, 0));
    CHECK_FALSE(check.keeps(three, three.size(), 1));
    CHECK_FALSE(check.keeps(three, three.size() + 1, 0));
    CHECK_FALSE(check.keeps(three, 100, 0));
    CHECK_FALSE(check.keeps(lost_sync, lost_sync.size(), 0));
    CHECK_FALSE(check.keeps(lost_second, lost_second.size(), 0));
    CHECK(check.dropped() == 6);
    CHECK(check.keeps(three, three.size(), 0));
    CHECK(check.dropped() == 6);
}

TEST_CASE("The loss is told once with its number and again only after the interval", "[satip][frames]")
{
    testing::RecordingDiagnostics diagnostics;
    SatIpFrameCheck check;
    const auto frame = packets(1);

    check.tell(diagnostics, start);
    CHECK(diagnostics.count(application::DiagnosticLevel::warning, "satip.frames") == 0);
    static_cast<void>(check.keeps(frame, 0, 0));
    static_cast<void>(check.keeps(frame, 0, 0));
    static_cast<void>(check.keeps(frame, 0, 0));
    check.tell(diagnostics, start + 1s);
    CHECK(diagnostics.count(application::DiagnosticLevel::warning, "satip.frames") == 1);
    CHECK(diagnostics.last_message("satip.frames").starts_with("3 received frames"));

    static_cast<void>(check.keeps(frame, 0, 0));
    check.tell(diagnostics, start + 2s);
    CHECK(diagnostics.count(application::DiagnosticLevel::warning, "satip.frames") == 1);
    check.tell(diagnostics, start + 1s + application::DropReport::interval);
    CHECK(diagnostics.count(application::DiagnosticLevel::warning, "satip.frames") == 2);
    CHECK(diagnostics.last_message("satip.frames").starts_with("1 received frames"));
    check.tell(diagnostics, start + 1h);
    CHECK(diagnostics.count(application::DiagnosticLevel::warning, "satip.frames") == 2);
}