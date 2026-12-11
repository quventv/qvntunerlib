#include <atomic>
#include <chrono>
#include <cstddef>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "application/silent_diagnostics.hpp"
#include "session/activity_watcher.hpp"

using namespace qvntuner;
using namespace std::chrono_literals;
using qvn::session::ActivitySnapshot;
using qvn::session::ActivityTiming;
using qvn::session::ActivityWatcher;

namespace {

bool eventually(const auto& condition)
{
    for (int attempt = 0; attempt < 5000; ++attempt) {
        if (condition()) { return true; }
        std::this_thread::sleep_for(1ms);
    }
    return false;
}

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

    std::size_t subscribed() const { return subscribers.load(); }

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
};

std::unique_ptr<ActivityWatcher> watch(Scene& scene, ActivityTiming timing = ActivityTiming{2ms, 3})
{
    return std::make_unique<ActivityWatcher>([&scene](qvn::session::ActivityDepth depth) { return scene.read(depth); },
        [&scene](const EventBody& body) { scene.publish(body); }, [&scene] { return scene.subscribed(); },
        std::make_shared<qvn::application::SilentDiagnostics>(), timing);
}

} // namespace

TEST_CASE("With no subscription the watcher reads nothing", "[activity][watcher]")
{
    Scene scene;
    const auto watcher = watch(scene);
    std::this_thread::sleep_for(60ms);
    CHECK(scene.read_count() == 0);
}

TEST_CASE("The first reading is a baseline and publishes nothing, the next ones publish what changed", "[activity][watcher]")
{
    Scene scene;
    const auto watcher = watch(scene);
    scene.subscribers = 1;
    watcher->wake();
    REQUIRE(eventually([&] { return scene.read_count() >= 2; }));
    CHECK(scene.published_count() == 0);
    scene.set([](ActivitySnapshot& snapshot) { snapshot.origin = LineupOrigin::scanned; snapshot.channels = 7; });
    REQUIRE(eventually([&] { return scene.published_count() >= 1; }));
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
    REQUIRE(eventually([&] { return scene.read_count() >= 7; }));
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
    REQUIRE(eventually([&] { return scene.read_count() >= 10; }));
    CHECK(scene.published_count() == 0);
}

TEST_CASE("A reading that fails is skipped and the next one is compared with the last that worked", "[activity][watcher]")
{
    Scene scene;
    const auto watcher = watch(scene);
    scene.subscribers = 1;
    watcher->wake();
    REQUIRE(eventually([&] { return scene.read_count() >= 2; }));
    scene.set([](ActivitySnapshot& snapshot) { snapshot.channels = 3; });
    {
        const std::scoped_lock lock(scene.mutex);
        scene.throw_next = true;
    }
    REQUIRE(eventually([&] { return scene.published_count() >= 1; }));
    CHECK(scene.published_count() == 1);
}

TEST_CASE("When the last subscription goes the watcher sleeps and forgets, so a change made meanwhile is not published", "[activity][watcher]")
{
    Scene scene;
    const auto watcher = watch(scene);
    scene.subscribers = 1;
    watcher->wake();
    REQUIRE(eventually([&] { return scene.read_count() >= 2; }));
    scene.subscribers = 0;
    std::this_thread::sleep_for(30ms);
    const auto reads = scene.read_count();
    std::this_thread::sleep_for(30ms);
    CHECK(scene.read_count() == reads);
    scene.set([](ActivitySnapshot& snapshot) { snapshot.channels = 99; });
    scene.subscribers = 1;
    watcher->wake();
    REQUIRE(eventually([&] { return scene.read_count() >= reads + 3; }));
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
        REQUIRE(eventually([&] { return scene.read_count() >= 1; }));
    }
    SUCCEED();
}

TEST_CASE("Stopping a watcher twice is no error", "[activity][watcher]")
{
    Scene scene;
    const auto watcher = watch(scene);
    watcher->stop();
    watcher->stop();
    watcher->wake();
    SUCCEED();
}
