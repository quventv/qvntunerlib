#include <chrono>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "../support/quiet_parts.hpp"
#include "../support/recording_telemetry.hpp"
#include "adapters/tsduck/tsduck_platform.hpp"
#include "adapters/tsduck/tsduck_reception.hpp"
#include "native_platform.hpp"

using namespace qvn;
using namespace std::chrono_literals;

namespace {

/// @brief What a reception is made from.
struct Rig {
    /// @brief The telemetry the store reports to.
    qvn::testing::RecordingTelemetry telemetry;
    /// @brief The guide store.
    application::GuideStore events{16, telemetry};
    /// @brief The signal board.
    application::SignalBoard signal{2};
    /// @brief The parts that make no sound.
    qvn::testing::QuietParts quiet{events, signal};
    /// @brief The fan-out of the packets.
    application::PacketFanOut packets{1 << 16};
    /// @brief The platform of the system.
    qvn::testing::NativePlatform platform;
};

} // namespace

TEST_CASE("A reception without a platform is refused", "[tsduck][reception]")
{
    Rig rig;

    CHECK_THROWS_AS(adapters::TsduckReception({":0"}, 500ms, rig.quiet.parts(), nullptr), std::invalid_argument);
}

TEST_CASE("A reception makes a stream for each device it names and refuses a tuner it does not", "[tsduck][reception]")
{
    Rig rig;
    adapters::TsduckReception reception({":0", ":1"}, 500ms, rig.quiet.parts(), rig.platform.value);

    const auto first = reception.stream(0, rig.packets);
    const auto second = reception.stream(1, rig.packets);

    CHECK(first != nullptr);
    CHECK(second != nullptr);
    CHECK(first != second);
    CHECK_THROWS_AS(reception.stream(2, rig.packets), std::out_of_range);
}

TEST_CASE("A reception makes the filter of a service, which has found nothing before any packet", "[tsduck][reception]")
{
    Rig rig;
    adapters::TsduckReception reception({":0"}, 500ms, rig.quiet.parts(), rig.platform.value);

    const auto filter = reception.filter(domain::ServiceId(1551));
    const auto other = reception.filter(domain::ServiceId(1552));

    REQUIRE(filter != nullptr);
    REQUIRE(other != nullptr);
    CHECK(filter != other);
    std::vector<std::uint8_t> kept;
    filter->filter({}, kept);
    CHECK(kept.empty());
}