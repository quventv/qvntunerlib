#include <memory>
#include <optional>
#include <thread>

#include <catch2/catch_test_macros.hpp>

#include "application/lineup_carriers.hpp"
#include "application/sharing_guide_tuners.hpp"

using namespace qvn::application;
using namespace std::chrono_literals;

namespace {

Channel channel(std::uint16_t service, std::uint32_t number, std::shared_ptr<const qvn::domain::Multiplex> carrier)
{
    return Channel{NumberedService{ScannedService{1, 1, qvn::domain::ServiceId(service), std::nullopt, "n"}, number}, std::move(carrier)};
}

std::shared_ptr<const qvn::domain::Multiplex> terrestrial(std::uint64_t hertz)
{
    return std::make_shared<qvn::domain::TerrestrialMultiplex>(qvn::domain::Frequency::from_hertz(hertz).value(), 8'000'000u, std::nullopt);
}

} // namespace

TEST_CASE("The carriers of a line-up are listed once each, in the order their channels come", "[application][guide][refresh]")
{
    Lineup lineup;
    const auto first = terrestrial(474'000'000);
    const auto second = terrestrial(482'000'000);
    lineup.replace({channel(1, 1, first), channel(2, 2, terrestrial(474'000'000)), channel(3, 3, second), channel(4, 4, first)});

    const auto carriers = LineupCarriers(lineup).carriers();

    REQUIRE(carriers.size() == 2);
    CHECK(carriers[0]->frequency().hertz() == 474'000'000);
    CHECK(carriers[1]->frequency().hertz() == 482'000'000);
}

TEST_CASE("An empty line-up has no carrier", "[application][guide][refresh]")
{
    const Lineup lineup;

    CHECK(LineupCarriers(lineup).carriers().empty());
}

TEST_CASE("A refresh takes a tuner nobody holds and gives it back, and is refused when all are held", "[application][guide][refresh]")
{
    MultiplexSharing sharing(1, 100ms);
    SharingGuideTuners tuners(sharing);

    auto taken = tuners.reserve();
    const auto refused = tuners.reserve();

    REQUIRE(taken);
    CHECK((*taken)->tuner() == 0);
    CHECK_FALSE((*taken)->revoked());
    REQUIRE_FALSE(refused);
    CHECK(refused.error() == LeaseError::tuner_busy);
    taken->reset();
    CHECK(tuners.reserve().has_value());
}

TEST_CASE("A recording that takes the tuner of a refresh makes its lease revoked", "[application][guide][refresh]")
{
    MultiplexSharing sharing(1, 2s);
    SharingGuideTuners tuners(sharing);
    auto taken = tuners.reserve();
    REQUIRE(taken);
    const auto multiplex = MultiplexKeyReader().read(*terrestrial(474'000'000));
    std::thread recording([&] { [[maybe_unused]] const auto held = sharing.lease<RecordingClaim>(multiplex); });

    for (int at = 0; at < 400 && !(*taken)->revoked(); ++at) { std::this_thread::sleep_for(5ms); }
    const bool revoked = (*taken)->revoked();
    taken->reset();
    recording.join();

    CHECK(revoked);
}

TEST_CASE("A viewer that takes the tuner of a refresh makes its lease revoked", "[application][guide][refresh]")
{
    MultiplexSharing sharing(1, 2s);
    SharingGuideTuners tuners(sharing);
    auto taken = tuners.reserve();
    REQUIRE(taken);
    const auto multiplex = MultiplexKeyReader().read(*terrestrial(474'000'000));
    std::thread viewer([&] { [[maybe_unused]] const auto held = sharing.lease<ViewerClaim>(multiplex); });

    for (int at = 0; at < 400 && !(*taken)->revoked(); ++at) { std::this_thread::sleep_for(5ms); }
    const bool revoked = (*taken)->revoked();
    taken->reset();
    viewer.join();

    CHECK(revoked);
}