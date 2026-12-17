#include <algorithm>
#include <bit>
#include <compare>
#include <cstdint>

#include <catch2/catch_test_macros.hpp>

#include "../support/present.hpp"
#include "application/teletext/recency_index.hpp"

using qvn::application::teletext::RecencyIndex;

namespace {

/// @brief A key that counts every comparison made with it, so the cost of an operation can be measured and not timed.
struct CountingKey {
    int value;

    inline static long comparisons = 0;

    [[nodiscard]] friend std::strong_ordering operator<=>(const CountingKey& left, const CountingKey& right) noexcept
    {
        ++comparisons;
        return left.value <=> right.value;
    }

    [[nodiscard]] friend bool operator==(const CountingKey&, const CountingKey&) noexcept = default;
};

} // namespace

TEST_CASE("The key used longest ago is the oldest and using a key again makes it the newest", "[teletext][recency]")
{
    RecencyIndex<int> index;
    index.touch(1);
    index.touch(2);
    index.touch(3);

    CHECK(qvn::testing::present(index.oldest()) == 1);
    index.touch(1);
    CHECK(qvn::testing::present(index.oldest()) == 2);
    CHECK(index.size() == 3);
}

TEST_CASE("An empty index has no oldest key and an erased key is gone", "[teletext][recency]")
{
    RecencyIndex<int> index;
    CHECK_FALSE(index.oldest().has_value());
    CHECK_FALSE(index.erase(5));

    index.touch(5);
    index.touch(6);

    CHECK(index.erase(5));
    CHECK(qvn::testing::present(index.oldest()) == 6);
    CHECK_FALSE(index.rank_of(5).has_value());
    CHECK(index.size() == 1);
}

TEST_CASE("A key that was used later ranks higher", "[teletext][recency]")
{
    RecencyIndex<int> index;
    index.touch(10);
    index.touch(20);
    index.touch(10);

    CHECK(qvn::testing::present(index.rank_of(10)) > qvn::testing::present(index.rank_of(20)));
}

TEST_CASE("Touching, ranking and erasing among a thousand keys costs a logarithm of comparisons, not a scan", "[teletext][recency]")
{
    RecencyIndex<CountingKey> index;
    for (int value = 0; value < 1024; ++value) { index.touch(CountingKey{value}); }
    long worst = 0;
    const auto measured = [&worst](auto&& operation) {
        CountingKey::comparisons = 0;
        operation();
        worst = std::max(worst, CountingKey::comparisons);
    };

    for (int value = 0; value < 1024; value += 7) {
        measured([&] { index.touch(CountingKey{value}); });
        measured([&] { static_cast<void>(index.rank_of(CountingKey{value})); });
    }
    for (int round = 0; round < 512; ++round) {
        const auto oldest = index.oldest();
        REQUIRE(oldest.has_value());
        measured([&] { static_cast<void>(index.erase(*oldest)); });
        measured([&] { index.touch(CountingKey{2000 + round}); });
    }

    // A tree stays within a multiple of its depth.
    const long scan = static_cast<long>(index.size());
    const long limit = 8L * std::bit_width(index.size());
    CHECK(limit < scan / 8);
    CHECK(worst <= limit);
    CHECK(index.size() == 1024);
}

TEST_CASE("Keys that compare equal are one key", "[teletext][recency]")
{
    CHECK(CountingKey{3} == CountingKey{3});
    CHECK_FALSE(CountingKey{3} == CountingKey{4});

    RecencyIndex<CountingKey> index;
    index.touch(CountingKey{3});
    index.touch(CountingKey{3});

    CHECK(index.size() == 1);
}