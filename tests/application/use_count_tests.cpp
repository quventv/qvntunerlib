#include <atomic>
#include <chrono>
#include <cstdint>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "../support/present.hpp"
#include "application/teletext/use_count.hpp"

using namespace std::chrono_literals;
using qvn::application::teletext::UseCount;
using Clock = UseCount::Clock;

namespace {

/// @brief The instant the objects of the cases are created at.
constexpr Clock::time_point start{std::chrono::seconds(1000)};

} // namespace

TEST_CASE("An object starts with its creator counted and cannot retire while it has a user", "[teletext][usecount]")
{
    UseCount use(start);

    CHECK(qvn::testing::present(use.users()) == 1);
    CHECK_FALSE(use.retire_if_unused(start + 1h, 1s));
    CHECK_FALSE(use.retired_for_good());
}

TEST_CASE("Users are counted and given back", "[teletext][usecount]")
{
    UseCount use(start);

    REQUIRE(use.try_acquire(start));
    REQUIRE(use.try_acquire(start));
    use.release(start);

    CHECK(qvn::testing::present(use.users()) == 2);
}

TEST_CASE("An unused object retires only after more than the idle time", "[teletext][usecount]")
{
    UseCount use(start);
    use.release(start);

    CHECK_FALSE(use.retire_if_unused(start + 1s, 1s));
    CHECK_FALSE(use.retired_for_good());
    CHECK(use.retire_if_unused(start + 1s + 1ms, 1s));
    CHECK(use.retired_for_good());
}

TEST_CASE("A use moves the instant the idle time is counted from", "[teletext][usecount]")
{
    UseCount use(start);
    use.release(start);
    REQUIRE(use.try_acquire(start + 10s));
    use.release(start + 10s);

    CHECK_FALSE(use.retire_if_unused(start + 10s + 1s, 1s));
    CHECK(use.retire_if_unused(start + 10s + 2s, 1s));
}

TEST_CASE("A retired object counts no user and says so", "[teletext][usecount]")
{
    UseCount use(start);
    use.release(start);
    REQUIRE(use.retire_if_unused(start + 1h, 1s));

    CHECK_FALSE(use.try_acquire(start + 2h));
    CHECK_FALSE(use.try_acquire(start + 2h));
    CHECK_FALSE(use.retire_if_unused(start + 3h, 1s));
}

TEST_CASE("An object with a user does not retire however long it waits", "[teletext][usecount]")
{
    UseCount use(start);
    REQUIRE(use.try_acquire(start));
    use.release(start);

    CHECK_FALSE(use.retire_if_unused(start + 24h, 1s));
    CHECK(qvn::testing::present(use.users()) == 1);
}

TEST_CASE("Users arriving while the object retires are counted before the decision or refused after it, never both", "[teletext][usecount]")
{
    std::atomic<int> counted_after_retirement{0};
    for (int round = 0; round < 200; ++round) {
        UseCount use(start);
        use.release(start);
        std::atomic<bool> retired{false};
        std::atomic<int> granted{0};
        std::vector<std::thread> users;
        users.reserve(3);
        for (int each = 0; each < 3; ++each) {
            users.emplace_back([&] {
                for (int attempt = 0; attempt < 50; ++attempt) {
                    const bool was_retired = retired.load();
                    if (use.try_acquire(start + 1h)) {
                        if (was_retired) { ++counted_after_retirement; }
                        ++granted;
                        use.release(start + 1h);
                    }
                }
            });
        }
        std::thread retiring([&] { retired = use.retire_if_unused(start + 2h, 1s); });
        retiring.join();
        for (auto& user : users) { user.join(); }

        CHECK((retired.load() ? use.retired_for_good() : !use.retired_for_good()));
        if (retired.load()) { CHECK(use.try_acquire(start + 3h) == false); }
    }
    CHECK(counted_after_retirement.load() == 0);
}

TEST_CASE("A retired object refuses new users and lets those already counted release", "[teletext][usecount]")
{
    UseCount use(start);
    REQUIRE(use.try_acquire(start));

    use.retire();

    CHECK(use.retired_for_good());
    CHECK_FALSE(use.try_acquire(start + 1s));
    CHECK_FALSE(use.users().has_value());
    use.release(start + 2s);
    use.release(start + 2s);
    CHECK_FALSE(use.retire_if_unused(start + 1h, 1s));
    CHECK_FALSE(use.try_acquire(start + 2h));
}

TEST_CASE("An object whose last user has just left is never retired by a decision that read its old instant", "[teletext][usecount]")
{
    constexpr int cycles = 20000;
    std::atomic<std::int64_t> published{0};
    std::atomic<bool> done{false};
    std::atomic<int> retired_early{0};
    UseCount use(start);
    use.release(start);

    std::thread deciding([&] {
        while (!done.load()) {
            const Clock::time_point now = start + std::chrono::hours(published.load());
            if (use.retire_if_unused(now, 1s)) { ++retired_early; }
        }
    });
    for (int cycle = 1; cycle <= cycles && retired_early.load() == 0; ++cycle) {
        // A use begins an hour before it ends.
        if (!use.try_acquire(start + std::chrono::hours(2 * cycle))) { break; }
        published.store(2 * cycle + 1);
        use.release(start + std::chrono::hours(2 * cycle + 1));
    }
    done = true;
    deciding.join();

    CHECK(retired_early.load() == 0);
}
