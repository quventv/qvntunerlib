#include <atomic>
#include <memory>
#include <thread>

#include <catch2/catch_test_macros.hpp>

#include "application/lineup.hpp"

using namespace qvn;

namespace {

/// @brief Makes a channel.
/// @param number The channel number.
/// @return The channel.
application::Channel channel(std::uint32_t number)
{
    const auto carrier = std::make_shared<domain::TerrestrialMultiplex>(domain::Frequency::from_hertz(546'000'000).value(), 8'000'000, std::nullopt);
    return {{application::ScannedService{12, 34, domain::ServiceId(static_cast<std::uint16_t>(number)), std::nullopt, "Fixture"}, number}, carrier};
}

} // namespace

TEST_CASE("An empty unsuccessful scan cannot erase a restored line-up", "[application][lineup]")
{
    application::Lineup lineup;
    CHECK(lineup.origin() == application::LineupOrigin::empty);
    lineup.replace_restored({channel(1)});
    CHECK(lineup.origin() == application::LineupOrigin::restored);
    lineup.replace({});
    CHECK(lineup.origin() == application::LineupOrigin::restored);
    REQUIRE(lineup.channel(1).has_value());
    lineup.replace({channel(2)});
    CHECK(lineup.origin() == application::LineupOrigin::scanned);
    CHECK_FALSE(lineup.channel(1).has_value());
    REQUIRE(lineup.channel(2).has_value());
    lineup.replace({});
    CHECK(lineup.origin() == application::LineupOrigin::scanned);
    CHECK(lineup.channel(2).has_value());
    lineup.replace_restored({channel(4)});
    CHECK(lineup.origin() == application::LineupOrigin::scanned);
    CHECK_FALSE(lineup.channel(4).has_value());
}

TEST_CASE("A restored line-up retains its original duplicate filtering and refuses invalid carriers", "[application][lineup]")
{
    application::Lineup lineup;
    auto invalid = channel(3);
    invalid.carrier.reset();
    lineup.replace_restored({channel(1), channel(1), invalid});
    CHECK(lineup.origin() == application::LineupOrigin::restored);
    const auto services = lineup.services();
    REQUIRE(services.size() == 1);
    CHECK(services.front().number == 1);
    lineup.replace_restored({invalid});
    CHECK(lineup.origin() == application::LineupOrigin::restored);
    CHECK(lineup.services().size() == 1);
    application::Lineup empty;
    empty.replace_restored({invalid});
    CHECK(empty.origin() == application::LineupOrigin::empty);
    CHECK(empty.services().empty());
}

TEST_CASE("Concurrent readers see legal origin states while scans replace the lineup", "[application][lineup]")
{
    application::Lineup lineup;
    lineup.replace_restored({channel(1)});
    std::atomic_bool valid = true;
    {
        const std::jthread reader([&](const std::stop_token& stop) {
            while (!stop.stop_requested()) {
                const auto origin = lineup.origin();
                if (origin != application::LineupOrigin::restored && origin != application::LineupOrigin::scanned) {
                    valid.store(false);
                }
                if (lineup.services().empty()) { valid.store(false); }
            }
        });
        for (std::uint32_t i = 2; i < 1000; ++i) {
            lineup.replace({channel(i)});
            lineup.replace({});
        }
    }
    CHECK(valid.load());
    CHECK(lineup.origin() == application::LineupOrigin::scanned);
    CHECK(lineup.channel(999).has_value());
}

TEST_CASE("Restored and scanned lineups publish valid channel mappings in numeric order", "[application][lineup]")
{
    application::Lineup lineup;
    auto wrong = channel(3);
    const domain::TerrestrialMultiplex other(domain::Frequency::from_hertz(554000000).value(), 8000000, std::nullopt);
    wrong.numbered.service.carrier = application::MultiplexKeyReader().read(other);
    auto duplicate = channel(2);
    duplicate.numbered.service.name = "Later duplicate";
    const std::vector channels{channel(9), channel(0), wrong, channel(2), duplicate, channel(1)};
    for (const bool restore : {true, false}) {
        if (restore) { lineup.replace_restored(channels); }
        else { lineup.replace(channels); }
        const auto services = lineup.services();
        REQUIRE(services.size() == 3);
        CHECK(services[0].number == 1);
        CHECK(services[1].number == 2);
        CHECK(services[1].service.name == "Fixture");
        CHECK(services[2].number == 9);
        CHECK_FALSE(lineup.channel(0));
        CHECK_FALSE(lineup.channel(3));
    }
}
