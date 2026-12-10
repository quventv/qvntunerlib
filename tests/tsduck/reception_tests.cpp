#include <chrono>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "../support/quiet_parts.hpp"
#include "../support/recording_telemetry.hpp"
#include "adapters/tsduck/tsduck_platform.hpp"
#include "adapters/tsduck/tsduck_reception.hpp"
#if defined(_WIN32)
#include "adapters/bda/bda_vendor_extensions.hpp"
#endif

using namespace qvn;
using namespace std::chrono_literals;

namespace {

struct TestPlatform {
#if defined(_WIN32)
    adapters::BdaVendorExtensions registry;
    std::shared_ptr<const adapters::TsduckPlatform> value = adapters::TsduckPlatform::create(registry);
#else
    std::shared_ptr<const adapters::TsduckPlatform> value = adapters::TsduckPlatform::create();
#endif
};

struct Rig {
    qvn::testing::RecordingTelemetry telemetry;
    application::GuideStore events{16, telemetry};
    application::SignalBoard signal{2};
    qvn::testing::QuietParts quiet{events, signal};
    application::PacketFanOut packets{1 << 16};
    TestPlatform platform;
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