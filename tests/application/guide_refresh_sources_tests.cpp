#include <memory>
#include <optional>
#include <thread>

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

#include "../support/eventually.hpp"
#include "application/lineup_carriers.hpp"
#include "application/sharing_guide_tuners.hpp"

using namespace qvn::application;
using namespace std::chrono_literals;

namespace {

/// @brief Makes a channel.
/// @param service The service identifier.
/// @param number The channel number.
/// @param carrier The carrier.
/// @return The channel.
Channel channel(std::uint16_t service, std::uint32_t number, std::shared_ptr<const qvn::domain::Multiplex> carrier)
{
    return Channel{NumberedService{ScannedService{1, 1, qvn::domain::ServiceId(service), std::nullopt, "n"}, number}, std::move(carrier)};
}

/// @brief Makes a terrestrial carrier.
/// @param hertz The frequency.
/// @return The carrier.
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

TEMPLATE_TEST_CASE("A viewer or a recording that takes the tuner of a refresh makes its lease revoked", "[application][guide][refresh]",
    ViewerClaim, RecordingClaim)
{
    MultiplexSharing sharing(1, 2s);
    SharingGuideTuners tuners(sharing);
    auto taken = tuners.reserve();
    REQUIRE(taken);
    const auto multiplex = MultiplexKeyReader().read(*terrestrial(474'000'000));
    std::jthread taker([&] { [[maybe_unused]] const auto held = sharing.lease<TestType>(multiplex); });

    const bool revoked = qvn::testing::eventually([&] { return (*taken)->revoked(); }, 2s);
    taken->reset();
    taker.join();

    CHECK(revoked);
}
