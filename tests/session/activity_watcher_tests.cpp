#include <atomic>
#include <chrono>
#include <cstddef>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "application/silent_diagnostics.hpp"
#include "session/activity_watcher.hpp"
#include "../support/eventually.hpp"
#include "../support/precondition_trap.hpp"

using namespace qvntuner;
using namespace std::chrono_literals;
using qvn::session::ActivitySnapshot;
using qvn::session::ActivityTiming;
using qvn::session::ActivityWatcher;

namespace {

// What the watcher reads and publishes, under a case's control.
struct Scene {
    ActivitySnapshot read(qvn::session::ActivityDepth depth)
    {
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

    void publish(const EventBody& body)
    {
        const std::scoped_lock lock(mutex);
        published.push_back(body);
    }

    // Counts each question the watcher asks.
    std::size_t subscribed() const { ++asked; return subscribers.load(); }
    std::size_t questions() const { return asked.load(); }

    std::size_t read_count() const { const std::scoped_lock lock(mutex); return reads; }
    std::size_t published_count() const { const std::scoped_lock lock(mutex); return published.size(); }
    void set(const std::function<void(ActivitySnapshot&)>& change) { const std::scoped_lock lock(mutex); change(current); }

    mutable std::mutex mutex;
    ActivitySnapshot current;
    std::vector<EventBody> published;
    std::vector<bool> asked_devices;
    std::size_t reads = 0;
    bool throw_next = false;
    std::atomic<std::size_t> subscribers{0};
    mutable std::atomic<std::size_t> asked{0};
};

std::unique_ptr<ActivityWatcher> watch(Scene& scene, ActivityTiming timing = ActivityTiming{2ms, 3})
{
    return std::make_unique<ActivityWatcher>([&scene](qvn::session::ActivityDepth depth) { return scene.read(depth); },
        [&scene](const EventBody& body) { scene.publish(body); }, [&scene] { return scene.subscribed(); },
        std::make_shared<qvn::application::SilentDiagnostics>(), timing);
}

} // namespace

TEST_CASE("A device interval of zero is a violated precondition, which no reading may divide by", "[activity][watcher][precondition]")
{
    const qvn::testing::PreconditionTrap trap;
    Scene scene;

    CHECK_THROWS_AS(watch(scene, ActivityTiming{2ms, 0}), qvn::testing::PreconditionViolation);
    CHECK(scene.read_count() == 0);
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
    REQUIRE(qvn::testing::eventually([&] { return watcher->readings() == 3; }));
    CHECK(watcher->readings() == scene.read_count());
    CHECK(scene.published_count() == 0);
}