#include <chrono>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <spdlog/logger.h>

#include "fake_backend.hpp"
#include "host/file_guide_persistence.hpp"
#include "host/guide_keeper.hpp"
#include "manual_steady_clock.hpp"
#include "precondition_trap.hpp"
#include "scratch_path.hpp"

using namespace qvn;
using namespace std::chrono_literals;

namespace {

/// @brief Makes an event that starts in an hour.
/// @param id The identifier.
/// @return The event.
application::GuideEvent coming(std::uint16_t id)
{
    const auto now = std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now());
    return application::GuideEvent{1, 1, domain::ServiceId(1), id, now + 1h, 1h, "t", ""};
}

/// @brief Reads the clock in whole seconds.
/// @return The instant.
std::chrono::sys_seconds now_seconds()
{
    return std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now());
}

/// @brief A session over a fake backend and the keeper of its guide, made in the order the host makes them.
struct Kept {
    /// @brief Makes the session and its keeper.
    /// @param data The data folder, or an empty path for none.
    /// @param interval How often the keeper saves.
    /// @param clock The clock of the session, or null for the system one.
    explicit Kept(const std::filesystem::path& data = {}, std::chrono::milliseconds interval = 1h, std::shared_ptr<const application::SteadyClock> clock = nullptr)
        : state(std::make_shared<testing::FakeBackendState>()),
          session(testing::session_from(dependencies(state, std::move(clock)))),
          keeper(session, log, {.data = data, .save_interval = interval})
    {
    }

    /// @brief Makes the dependencies of the session.
    /// @param state The state of the fake backend.
    /// @param clock The clock, or null to keep the default.
    /// @return The dependencies.
    static session::SessionDependencies dependencies(const std::shared_ptr<testing::FakeBackendState>& state, std::shared_ptr<const application::SteadyClock> clock)
    {
        auto made = testing::dependencies_for(state);
        if (clock) { made.clock = session::NotNull<std::shared_ptr<const application::SteadyClock>>(std::move(clock)); }
        return made;
    }

    /// @brief The store of the session, where a refresh or a case puts events.
    [[nodiscard]] application::GuideStore& events() const
    {
        const auto held = qvntuner::SessionAccess().hold(session);
        REQUIRE(held.has_value());
        return held->roles->events;
    }

    /// @brief The state of the fake backend.
    std::shared_ptr<testing::FakeBackendState> state;
    /// @brief The logger of the keeper.
    std::shared_ptr<spdlog::logger> log = std::make_shared<spdlog::logger>("guide-keeper");
    /// @brief The session.
    qvntuner::Session session;
    /// @brief The keeper.
    host::GuideKeeper keeper;
};

} // namespace

TEST_CASE("The guide of an earlier run is back before anything is served", "[host][guide][keeper]")
{
    const testing::ScratchPath folder("qvn-guide-keeper");
    std::filesystem::create_directories(folder.path());
    {
        host::FileGuidePersistence earlier(folder.path(), std::make_shared<spdlog::logger>("earlier"));
        const std::vector<application::GuideEvent> events{coming(1), coming(2)};
        REQUIRE(earlier.save(events, now_seconds()));
    }

    const Kept kept(folder.path());

    CHECK(kept.keeper.restored() == 2);
    CHECK_FALSE(kept.keeper.saving());
    CHECK(kept.events().size() == 2);
    std::error_code ignored;
    std::filesystem::remove_all(folder.path(), ignored);
}

TEST_CASE("What the guide gathered is on disk when the keeper is destroyed", "[host][guide][keeper]")
{
    const testing::ScratchPath folder("qvn-guide-keeper");
    std::filesystem::create_directories(folder.path());
    {
        Kept kept(folder.path());
        kept.keeper.start_saving();
        REQUIRE(kept.events().put(coming(7), now_seconds()) == application::GuidePutResult::stored);
    }

    host::FileGuidePersistence later(folder.path(), std::make_shared<spdlog::logger>("later"));
    const auto kept = later.load();

    REQUIRE(kept.size() == 1);
    CHECK(kept.front().event == 7);
    std::error_code ignored;
    std::filesystem::remove_all(folder.path(), ignored);
}

TEST_CASE("The events present when saving starts are on disk with the clock unmoved", "[host][guide][keeper]")
{
    const testing::ScratchPath folder("qvn-guide-keeper");
    std::filesystem::create_directories(folder.path());
    const auto clock = std::make_shared<testing::ManualSteadyClock>();
    Kept kept(folder.path(), 60s, clock);
    REQUIRE(kept.events().put(coming(5), now_seconds()) == application::GuidePutResult::stored);

    kept.keeper.start_saving();
    REQUIRE(clock->until_paused(1));

    host::FileGuidePersistence reader(folder.path(), std::make_shared<spdlog::logger>("reader"));
    const auto saved = reader.load();
    REQUIRE(saved.size() == 1);
    CHECK(saved.front().event == 5);
    CHECK(kept.keeper.saving());
    std::error_code ignored;
    std::filesystem::remove_all(folder.path(), ignored);
}

TEST_CASE("Starting to save twice keeps one saver", "[host][guide][keeper]")
{
    const testing::ScratchPath folder("qvn-guide-keeper");
    std::filesystem::create_directories(folder.path());
    const auto clock = std::make_shared<testing::ManualSteadyClock>();
    Kept kept(folder.path(), 60s, clock);

    kept.keeper.start_saving();
    kept.keeper.start_saving();
    REQUIRE(clock->until_paused(1));

    CHECK_FALSE(clock->until_paused(2, 50ms));
    std::error_code ignored;
    std::filesystem::remove_all(folder.path(), ignored);
}

TEST_CASE("Without a data folder no snapshot is kept, nothing is restored and no saver starts", "[host][guide][keeper]")
{
    Kept kept;

    kept.keeper.start_saving();

    CHECK(kept.keeper.restored() == 0);
    CHECK_FALSE(kept.keeper.saving());
}

TEST_CASE("The snapshot holds at most the events the store of the session keeps", "[host][guide][keeper]")
{
    const testing::ScratchPath folder("qvn-guide-keeper");
    std::filesystem::create_directories(folder.path());
    const Kept kept(folder.path());

    CHECK(kept.events().capacity() == application::guide_event_capacity);
    std::error_code ignored;
    std::filesystem::remove_all(folder.path(), ignored);
}

TEST_CASE("A missing logger or a session that was moved from is a violated precondition", "[host][guide][keeper][precondition]")
{
    const qvn::testing::PreconditionTrap trap;
    const auto state = std::make_shared<testing::FakeBackendState>();
    auto session = testing::session_from(testing::dependencies_for(state));
    const auto log = std::make_shared<spdlog::logger>("guide-keeper");

    CHECK_THROWS_AS(host::GuideKeeper(session, nullptr, {}), qvn::testing::PreconditionViolation);
    const auto taker = std::move(session);
    // NOLINTNEXTLINE(bugprone-use-after-move) Justification: the case reads a moved-from object.
    CHECK_THROWS_AS(host::GuideKeeper(session, log, {}), qvn::testing::PreconditionViolation);
}