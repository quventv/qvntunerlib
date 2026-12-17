#include <atomic>
#include <chrono>
#include <cstddef>
#include <functional>
#include <latch>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <variant>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "../support/eventually.hpp"
#include "../support/precondition_trap.hpp"
#include "application/silent_diagnostics.hpp"
#include "session/activity_watcher.hpp"

using namespace qvntuner;
using namespace std::chrono_literals;
using qvn::session::ActivitySnapshot;
using qvn::session::ActivityTiming;
using qvn::session::ActivityWatcher;

namespace {

/// @brief What the watcher reads and publishes, under the control of a case.
struct Scene {
    /// @brief Reads the session, as the watcher asks.
    /// @param depth How much to read.
    /// @return The snapshot.
    /// @exception std::runtime_error The next reading was set to fail.
    ActivitySnapshot read(qvn::session::ActivityDepth depth)
    {
        if (during_read) { during_read(); }
        const bool with_devices = depth == qvn::session::ActivityDepth::with_devices;
        const std::scoped_lock lock(mutex);
        ++reads;
        asked_devices.push_back(with_devices);
        if (throw_next) {
            throw_next = false;
            throw std::runtime_error("Fixture reading failed");
        }
        auto snapshot = current;
        if (!with_devices) { snapshot.devices.reset(); }
        return snapshot;
    }

    /// @brief Takes an event the watcher publishes.
    /// @param body The body.
    /// @exception std::runtime_error This is the call set to fail.
    void publish(const EventBody& body)
    {
        const std::scoped_lock lock(mutex);
        if (++publish_calls == throw_at_publish) { throw std::runtime_error("Fixture publisher failed"); }
        published.push_back(body);
    }

    /// @brief Answers how many subscribers there are, and counts the question.
    /// @return The number of subscribers.
    std::size_t subscribed() const { const auto seen = subscribers.load(); ++asked; return seen; }
    /// @brief Counts the questions the watcher asked; the count rises after the answer, not before.
    /// @return The count.
    std::size_t questions() const { return asked.load(); }

    /// @brief Counts the readings.
    /// @return The count.
    std::size_t read_count() const { const std::scoped_lock lock(mutex); return reads; }
    /// @brief Counts the events published.
    /// @return The count.
    std::size_t published_count() const { const std::scoped_lock lock(mutex); return published.size(); }
    /// @brief Changes what the next readings give.
    /// @param change The change.
    void set(const std::function<void(ActivitySnapshot&)>& change) { const std::scoped_lock lock(mutex); change(current); }

    /// @brief Runs first in a reading; set before the watcher starts.
    std::function<void()> during_read;
    /// @brief Guards the fields a reading and a publication touch.
    mutable std::mutex mutex;
    /// @brief What a reading gives.
    ActivitySnapshot current;
    /// @brief The events published.
    std::vector<EventBody> published;
    /// @brief Whether each reading asked for the devices.
    std::vector<bool> asked_devices;
    /// @brief How many readings were made.
    std::size_t reads = 0;
    /// @brief How many events were offered for publication.
    std::size_t publish_calls = 0;
    /// @brief The publisher call, from one, that throws; zero for none.
    std::size_t throw_at_publish = 0;
    /// @brief Whether the next reading fails.
    bool throw_next = false;
    /// @brief How many subscribers there are.
    std::atomic<std::size_t> subscribers{0};
    /// @brief How many questions were asked.
    mutable std::atomic<std::size_t> asked{0};
};

/// @brief Starts a watcher over a scene.
/// @param scene The scene.
/// @param timing The paces of the watcher.
/// @return The watcher.
std::unique_ptr<ActivityWatcher> watch(Scene& scene, ActivityTiming timing = ActivityTiming{2ms, 3})
{
    return std::make_unique<ActivityWatcher>([&scene](qvn::session::ActivityDepth depth) { return scene.read(depth); },
        [&scene](const EventBody& body) { scene.publish(body); }, [&scene] { return scene.subscribed(); },
        std::make_shared<qvn::application::SilentDiagnostics>(), timing);
}

/// @brief Holds a reading until the case lets it go.
struct Gate {
    /// @brief Opens when the gate is released.
    std::latch opened{1};
    /// @brief Whether the gate was released.
    std::atomic<bool> released{false};

    /// @brief Releases the gate, once.
    void release()
    {
        if (!released.exchange(true)) { opened.count_down(); }
    }
};

/// @brief Frees the gate before the watcher is joined.
struct Releaser {
    /// @brief The gate.
    Gate& gate;
    /// @brief Releases the gate.
    ~Releaser() { gate.release(); }
};

} // namespace

TEST_CASE("Paces that no reading may divide by or wait on cannot be made, whatever watcher they are given to", "[activity][watcher][precondition]")
{
    const qvn::testing::PreconditionTrap trap;

    CHECK_THROWS_AS(ActivityTiming(2ms, 0), qvn::testing::PreconditionViolation);
    CHECK_THROWS_AS(ActivityTiming(0ms, 3), qvn::testing::PreconditionViolation);
    CHECK_THROWS_AS(ActivityTiming(-5ms, 3), qvn::testing::PreconditionViolation);
    const ActivityTiming least(1ms, 1);
    CHECK(least.period() == 1ms);
    CHECK(least.device_every() == 1);
    const ActivityTiming usual;
    CHECK(usual.period() == 250ms);
    CHECK(usual.device_every() == 8);
}

TEST_CASE("With no subscription the watcher reads nothing, however often it is woken", "[activity][watcher]")
{
    Scene scene;
    const auto watcher = watch(scene);
    // Two questions: it asked, then slept.
    REQUIRE(qvn::testing::eventually([&] { return scene.questions() >= 2; }));
    for (int round = 0; round < 3; ++round) {
        const auto before = scene.questions();
        watcher->wake();
        REQUIRE(qvn::testing::eventually([&] { return scene.questions() > before; }));
    }
    CHECK(scene.read_count() == 0);
}

TEST_CASE("The first reading is a baseline and publishes nothing, the next ones publish what changed", "[activity][watcher]")
{
    Scene scene;
    const auto watcher = watch(scene);
    scene.subscribers = 1;
    watcher->wake();
    REQUIRE(qvn::testing::eventually([&] { return scene.read_count() >= 2; }));
    CHECK(scene.published_count() == 0);
    scene.set([](ActivitySnapshot& snapshot) { snapshot.origin = LineupOrigin::scanned; snapshot.channels = 7; });
    REQUIRE(qvn::testing::eventually([&] { return scene.published_count() >= 1; }));
    const std::scoped_lock lock(scene.mutex);
    REQUIRE(std::holds_alternative<LineupEvent>(scene.published.front()));
    CHECK(std::get<LineupEvent>(scene.published.front()).channels == 7);
    CHECK(scene.published.size() == 1);
}

TEST_CASE("The devices are asked of the machine once in so many readings", "[activity][watcher]")
{
    Scene scene;
    const auto watcher = watch(scene, ActivityTiming{1ms, 3});
    scene.subscribers = 1;
    watcher->wake();
    REQUIRE(qvn::testing::eventually([&] { return scene.read_count() >= 7; }));
    const std::scoped_lock lock(scene.mutex);
    CHECK(scene.asked_devices[0]);
    CHECK_FALSE(scene.asked_devices[1]);
    CHECK_FALSE(scene.asked_devices[2]);
    CHECK(scene.asked_devices[3]);
    CHECK(scene.asked_devices[6]);
}

TEST_CASE("A reading without the devices keeps the devices of the reading before, so no device event is made out of nothing", "[activity][watcher]")
{
    Scene scene;
    scene.set([](ActivitySnapshot& snapshot) { snapshot.devices = std::vector<Device>{Device{}}; });
    const auto watcher = watch(scene, ActivityTiming{1ms, 4});
    scene.subscribers = 1;
    watcher->wake();
    REQUIRE(qvn::testing::eventually([&] { return scene.read_count() >= 10; }));
    CHECK(scene.published_count() == 0);
}

TEST_CASE("A reading that fails is skipped and the next one is compared with the last that worked", "[activity][watcher]")
{
    Scene scene;
    const auto watcher = watch(scene);
    scene.subscribers = 1;
    watcher->wake();
    REQUIRE(qvn::testing::eventually([&] { return scene.read_count() >= 2; }));
    scene.set([](ActivitySnapshot& snapshot) { snapshot.channels = 3; });
    {
        const std::scoped_lock lock(scene.mutex);
        scene.throw_next = true;
    }
    REQUIRE(qvn::testing::eventually([&] { return scene.published_count() >= 1; }));
    CHECK(scene.published_count() == 1);
}

TEST_CASE("When the last subscription goes the watcher sleeps and forgets, so a change made meanwhile is not published", "[activity][watcher]")
{
    Scene scene;
    const auto watcher = watch(scene);
    scene.subscribers = 1;
    watcher->wake();
    REQUIRE(qvn::testing::eventually([&] { return scene.read_count() >= 2; }));
    scene.subscribers = 0;
    const auto before = scene.questions();
    // Two questions: it saw none, then slept.
    REQUIRE(qvn::testing::eventually([&] { return scene.questions() >= before + 2; }));
    const auto reads = scene.read_count();
    for (int round = 0; round < 3; ++round) {
        const auto asked = scene.questions();
        watcher->wake();
        REQUIRE(qvn::testing::eventually([&] { return scene.questions() > asked; }));
    }
    CHECK(scene.read_count() == reads);
    scene.set([](ActivitySnapshot& snapshot) { snapshot.channels = 99; });
    scene.subscribers = 1;
    watcher->wake();
    REQUIRE(qvn::testing::eventually([&] { return scene.read_count() >= reads + 3; }));
    CHECK(scene.published_count() == 0);
}

TEST_CASE("A watcher that is destroyed while it reads or sleeps ends at once", "[activity][watcher]")
{
    Scene scene;
    {
        const auto idle = watch(scene);
    }
    scene.subscribers = 1;
    {
        const auto busy = watch(scene);
        busy->wake();
        REQUIRE(qvn::testing::eventually([&] { return scene.read_count() >= 1; }));
    }
    // The destructor joined the thread.
    const auto reads = scene.read_count();
    const auto questions = scene.questions();
    scene.subscribers = 2;
    CHECK(scene.read_count() == reads);
    CHECK(scene.questions() == questions);
}

TEST_CASE("Stopping a watcher twice is no error", "[activity][watcher]")
{
    Scene scene;
    const auto watcher = watch(scene);
    scene.subscribers = 1;
    watcher->wake();
    REQUIRE(qvn::testing::eventually([&] { return scene.read_count() >= 1; }));
    watcher->stop();
    watcher->stop();
    const auto reads = scene.read_count();
    const auto questions = scene.questions();
    // The thread is gone, so a wake changes nothing.
    watcher->wake();
    scene.subscribers = 2;
    watcher->wake();
    CHECK(scene.read_count() == reads);
    CHECK(scene.questions() == questions);
}

TEST_CASE("A watcher whose period never ends reads once for each wake while someone listens, and publishes nothing for a quiet session", "[activity][watcher][wake]")
{
    Scene scene;
    scene.subscribers = 1;
    const auto watcher = watch(scene, ActivityTiming{std::chrono::hours(1), 3});
    // The baseline is read at once; no period passes.
    REQUIRE(qvn::testing::eventually([&] { return watcher->readings() == 1; }));

    watcher->wake();
    REQUIRE(qvn::testing::eventually([&] { return watcher->readings() == 2; }));

    // With none listening a wake reads nothing.
    scene.subscribers = 0;
    const auto asked = scene.questions();
    watcher->wake();
    REQUIRE(qvn::testing::eventually([&] { return scene.questions() > asked; }));
    scene.subscribers = 1;
    watcher->wake();
    // A late wake may read once more.
    REQUIRE(qvn::testing::eventually([&] { return watcher->readings() >= 3 && watcher->readings() == scene.read_count(); }));
    CHECK(scene.published_count() == 0);
}

TEST_CASE("A wake that arrives while the session is being read is not lost, though the period never ends", "[activity][watcher][wake][race]")
{
    Scene scene;
    scene.subscribers = 1;
    Gate gate;
    std::latch inside{1};
    std::atomic<bool> first{true};
    scene.during_read = [&] {
        if (first.exchange(false)) {
            inside.count_down();
            gate.opened.wait();
        }
    };
    const auto watcher = watch(scene, ActivityTiming{std::chrono::hours(1), 3});
    const Releaser releaser{gate};
    REQUIRE(qvn::testing::eventually([&] { return inside.try_wait(); }));

    watcher->wake();
    gate.release();

    CHECK(qvn::testing::eventually([&] { return watcher->readings() == 2; }));
    CHECK(scene.published_count() == 0);
}

TEST_CASE("Destroying the watcher while the session is being read waits for the reading to return", "[activity][watcher][race]")
{
    Scene scene;
    scene.subscribers = 1;
    Gate gate;
    std::latch inside{1};
    std::atomic<bool> first{true};
    std::atomic<bool> returned{false};
    scene.during_read = [&] {
        if (first.exchange(false)) {
            inside.count_down();
            gate.opened.wait();
            returned = true;
        }
    };
    auto watcher = watch(scene, ActivityTiming{std::chrono::hours(1), 3});
    std::atomic<bool> read_had_returned{false};
    std::atomic<bool> destroying_started{false};
    std::jthread destroying;
    const Releaser releaser{gate};
    REQUIRE(qvn::testing::eventually([&] { return inside.try_wait(); }));

    destroying = std::jthread([&] {
        destroying_started = true;
        watcher.reset();
        read_had_returned = returned.load();
    });
    REQUIRE(qvn::testing::eventually([&] { return destroying_started.load(); }));
    gate.release();
    destroying.join();

    CHECK(read_had_returned.load());
    CHECK(watcher == nullptr);
}

TEST_CASE("A publisher that throws in the middle of a reading loses the rest of its events and repeats none", "[activity][watcher]")
{
    Scene scene;
    scene.set([](ActivitySnapshot& snapshot) { snapshot.tuners = {qvntuner::TunerOccupancy{0}}; });
    scene.throw_at_publish = 2;
    scene.subscribers = 1;
    const auto watcher = watch(scene);
    REQUIRE(qvn::testing::eventually([&] { return scene.read_count() >= 2; }));

    scene.set([](ActivitySnapshot& snapshot) {
        snapshot.channels = 4;
        snapshot.tuners[0].use = qvntuner::TunerUse::viewing;
    });
    REQUIRE(qvn::testing::eventually([&] { return scene.published_count() == 1; }));
    const auto reads = scene.read_count();
    REQUIRE(qvn::testing::eventually([&] { return scene.read_count() >= reads + 4; }));

    CHECK(scene.published_count() == 1);
    const std::scoped_lock lock(scene.mutex);
    CHECK(std::holds_alternative<LineupEvent>(scene.published.front()));
}

TEST_CASE("A first reading that fails leaves no baseline, so the first one that works publishes nothing and the next change is published", "[activity][watcher]")
{
    Scene scene;
    scene.subscribers = 1;
    scene.throw_next = true;
    scene.set([](ActivitySnapshot& snapshot) { snapshot.channels = 5; });
    const auto watcher = watch(scene);
    REQUIRE(qvn::testing::eventually([&] { return scene.read_count() >= 4; }));
    CHECK(scene.published_count() == 0);

    scene.set([](ActivitySnapshot& snapshot) { snapshot.channels = 6; });
    REQUIRE(qvn::testing::eventually([&] { return scene.published_count() == 1; }));
    const std::scoped_lock lock(scene.mutex);
    REQUIRE(std::holds_alternative<LineupEvent>(scene.published.front()));
    CHECK(std::get<LineupEvent>(scene.published.front()).channels == 6);
}