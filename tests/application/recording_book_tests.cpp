#include <chrono>
#include <memory>
#include <optional>
#include <string>

#include <catch2/catch_test_macros.hpp>

#include "application/multiplex_sharing.hpp"
#include "application/recording_book.hpp"

using namespace qvn::application;
using namespace std::chrono_literals;
using qvn::domain::Frequency;
using qvn::domain::ServiceId;
using qvn::domain::TerrestrialMultiplex;

namespace {

/// @brief The clock of the book.
using Clock = RecordingBook::Clock;

/// @brief What a case needs to hold recordings: a carrier, a sharing and a book.
struct Rig {
    /// @brief The carrier every recording is made of.
    std::shared_ptr<const TerrestrialMultiplex> carrier = std::make_shared<TerrestrialMultiplex>(Frequency::from_hertz(546'000'000).value(), 8'000'000u, std::nullopt);
    /// @brief Who holds which tuner.
    MultiplexSharing sharing{4, 50ms};
    /// @brief The book under test.
    RecordingBook book;

    /// @brief Makes an identifier.
    /// @param fill The character it is made of.
    /// @return The identifier.
    std::string identifier(char fill) const { return std::string(32, fill); }

    /// @brief Takes a recording and enters it in the book.
    /// @param fill The character the identifier is made of.
    /// @param channel The channel number.
    /// @param tuner The tuner.
    /// @param deadline When the recording runs out if nothing reads it.
    /// @return Where the book holds it.
    RecordingBook::Iterator add(char fill, std::uint32_t channel, std::size_t tuner, Clock::time_point deadline)
    {
        auto lease = sharing.lease<RecordingClaim>(MultiplexKeyReader().read(*carrier));
        REQUIRE(lease.has_value());
        book.add(RecordingLease{identifier(fill), channel, tuner},
            Channel{NumberedService{ScannedService{1, 1, ServiceId(7), std::nullopt, "n"}, channel}, carrier}, std::move(*lease), deadline);
        return book.find(identifier(fill));
    }
};

} // namespace

TEST_CASE("An identifier names a recording only when every one of its thirty-two characters does", "[application][recordings]")
{
    Rig rig;
    const auto base = Clock::time_point{} + 100s;
    REQUIRE(rig.add('a', 5, 0, base) != rig.book.end());
    CHECK(rig.book.find(rig.identifier('a')) != rig.book.end());
    for (std::size_t digit = 0; digit < 32; ++digit) {
        auto near = rig.identifier('a');
        near[digit] = 'b';
        CHECK(rig.book.find(near) == rig.book.end());
    }
    CHECK(rig.book.find(std::string(31, 'a')) == rig.book.end());
    CHECK(rig.book.find(std::string(33, 'a')) == rig.book.end());
    CHECK(rig.book.find({}) == rig.book.end());
}

TEST_CASE("A recording that a stream reads does not run out, and one that nothing reads does at its deadline", "[application][recordings]")
{
    Rig rig;
    const auto now = Clock::time_point{} + 100s;
    const auto early = rig.add('a', 5, 0, now + 10s);
    const auto late = rig.add('b', 6, 1, now + 60s);
    CHECK(rig.book.expired(now).empty());
    CHECK(rig.book.earliest_deadline() == now + 10s);

    early->second->active_streams = 1;
    CHECK(rig.book.earliest_deadline() == now + 60s);
    CHECK(rig.book.expired(now + 20s).empty());
    early->second->active_streams = 0;

    const auto out = rig.book.expired(now + 10s);
    REQUIRE(out.size() == 1);
    CHECK(out.front()->first == rig.identifier('a'));
    CHECK(rig.book.expired(now + 70s).size() == 2);
    static_cast<void>(late);
}

TEST_CASE("When the clock cannot be read every idle recording is taken as out of time, and a read one still is not", "[application][recordings]")
{
    Rig rig;
    const auto first = rig.add('a', 5, 0, Clock::time_point::max());
    rig.add('b', 6, 1, Clock::time_point::max());
    first->second->active_streams = 2;
    const auto out = rig.book.expired(std::nullopt);
    REQUIRE(out.size() == 1);
    CHECK(out.front()->first == rig.identifier('b'));
}

TEST_CASE("The book lists its leases by identifier, tells the channel a tuner records and forgets what is erased", "[application][recordings]")
{
    Rig rig;
    const auto now = Clock::time_point{} + 100s;
    rig.add('b', 6, 1, now);
    const auto first = rig.add('a', 5, 0, now);
    const auto leases = rig.book.list();
    REQUIRE(leases.size() == 2);
    CHECK(leases[0].id == rig.identifier('a'));
    CHECK(leases[1].id == rig.identifier('b'));
    CHECK(rig.book.channel_on(0) == 5U);
    CHECK(rig.book.channel_on(1) == 6U);
    CHECK_FALSE(rig.book.channel_on(2).has_value());
    rig.book.erase(first);
    CHECK_FALSE(rig.book.channel_on(0).has_value());
    CHECK(rig.book.list().size() == 1);
    CHECK(rig.book.earliest_deadline() == now);
}