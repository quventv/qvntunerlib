#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <future>
#include <latch>
#include <memory>
#include <new>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <system_error>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "../support/eventually.hpp"
#include "../support/recording_diagnostics.hpp"
#include "application/event_dispatcher.hpp"
#include "application/silent_diagnostics.hpp"

using namespace qvn::application;
using namespace std::chrono_literals;

namespace {

/// @brief A value of each kind the queue is tested with.
struct Probe {
    /// @brief The kinds of event.
    enum class Kind {
        /// @brief Progress, which a newer one of its subject replaces.
        progress,
        /// @brief A fact, which is never replaced.
        fact,
        /// @brief The count of the events lost.
        missed,
        /// @brief The end of the subscription.
        ended
    };

    /// @brief The number the queue gave the event.
    std::uint64_t sequence = 0;
    /// @brief The kind.
    Kind kind = Kind::fact;
    /// @brief What the progress is about.
    int subject = 0;
    /// @brief The value the event carries.
    int value = 0;
    /// @brief The events a `missed` event counts.
    std::uint64_t lost = 0;
};

/// @brief The rules of the queue of probes.
struct ProbePolicy {
    /// @brief Tells whether a newer event replaces a pending one.
    /// @param older The pending event.
    /// @param newer The new event.
    /// @return `true` for two progress events of one subject; otherwise, `false`.
    [[nodiscard]] static bool replaces(const Probe& older, const Probe& newer) noexcept
    {
        return older.kind == Probe::Kind::progress && newer.kind == Probe::Kind::progress && older.subject == newer.subject;
    }
    /// @brief Writes the number of an event into it.
    /// @param event The event.
    /// @param number The number.
    static void stamp(Probe& event, std::uint64_t number) noexcept { event.sequence = number; }

    /// @brief Makes the event that counts the events lost.
    /// @param count The events lost.
    /// @param number The number of the event.
    /// @return The event.
    [[nodiscard]] static Probe missed(std::uint64_t count, std::uint64_t number) { return Probe{number, Probe::Kind::missed, 0, 0, count}; }

    /// @brief Makes the event that ends the subscription.
    /// @param number The number of the event.
    /// @return The event.
    [[nodiscard]] static Probe ended(std::uint64_t number) { return Probe{number, Probe::Kind::ended, 0, 0, 0}; }

    /// @brief Reads the count a `missed` event holds.
    /// @param event The event.
    /// @return The count, or nothing for another kind.
    [[nodiscard]] static std::optional<std::uint64_t> missed_count(const Probe& event) noexcept
    {
        return event.kind == Probe::Kind::missed ? std::optional<std::uint64_t>(event.lost) : std::nullopt;
    }
};

static_assert(EventPolicy<ProbePolicy, Probe>);

using ProbeQueue = EventQueue<Probe, ProbePolicy>;

/// @brief Makes a progress event.
/// @param subject What it is about.
/// @param value The value.
/// @return The event.
Probe progress(int subject, int value) { return Probe{0, Probe::Kind::progress, subject, value, 0}; }
/// @brief Makes a fact.
/// @param value The value.
/// @return The event.
Probe fact(int value) { return Probe{0, Probe::Kind::fact, 0, value, 0}; }

/// @brief Takes every event out of a queue.
/// @tparam Queue The type of the queue.
/// @param queue The queue.
/// @return The events, in order.
template <class Queue>
std::vector<Probe> drain(Queue& queue)
{
    std::vector<Probe> taken;
    while (auto event = queue.take()) { taken.push_back(*event); }
    return taken;
}

/// @brief Records what it is given; a case can hold it.
class Recorder final {
public:
    /// @brief Takes an event, waiting while the case holds the receiver.
    /// @param event The event.
    void deliver(const Probe& event) noexcept
    {
        std::function<void(const Probe&)> hook;
        {
            std::unique_lock lock(mutex_);
            entered_ = true;
            changed_.notify_all();
            hook = on_event_;
            gate_.wait(lock, [&] { return !closed_; });
        }
        if (hook) { hook(event); }
        const std::scoped_lock lock(mutex_);
        events_.push_back(event);
        changed_.notify_all();
    }

    /// @brief Makes the next delivery wait.
    void hold() { const std::scoped_lock lock(mutex_); closed_ = true; entered_ = false; }

    /// @brief Lets the waiting delivery go on.
    void release() { const std::scoped_lock lock(mutex_); closed_ = false; gate_.notify_all(); }

    /// @brief Sets a function that runs for each event.
    /// @param hook The function.
    void on_event(std::function<void(const Probe&)> hook) { const std::scoped_lock lock(mutex_); on_event_ = std::move(hook); }

    /// @brief Waits until a delivery has begun.
    /// @return `true` if one did within ten seconds; otherwise, `false`.
    bool wait_entered()
    {
        std::unique_lock lock(mutex_);
        return changed_.wait_for(lock, 10s, [&] { return entered_; });
    }

    /// @brief Waits until some events were recorded.
    /// @param count The number of events.
    /// @return `true` if that many came within ten seconds; otherwise, `false`.
    bool wait_for_count(std::size_t count)
    {
        std::unique_lock lock(mutex_);
        return changed_.wait_for(lock, 10s, [&] { return events_.size() >= count; });
    }

    /// @brief Gets the events recorded.
    /// @return The events, in order.
    [[nodiscard]] std::vector<Probe> events() const { const std::scoped_lock lock(mutex_); return events_; }

private:
    /// @brief Guards the state.
    mutable std::mutex mutex_;
    /// @brief Signalled when a delivery begins or an event is recorded.
    std::condition_variable changed_;
    /// @brief Signalled when the case releases the receiver.
    std::condition_variable gate_;
    /// @brief The events recorded.
    std::vector<Probe> events_;
    /// @brief The function that runs for each event.
    std::function<void(const Probe&)> on_event_;
    /// @brief Whether the case holds the receiver.
    bool closed_ = false;
    /// @brief Whether a delivery has begun.
    bool entered_ = false;
};

/// @brief Makes a port that writes nothing.
/// @return The port.
std::shared_ptr<Diagnostics> quiet() { return std::make_shared<SilentDiagnostics>(); }

} // namespace

using ProbeDispatcher = EventDispatcher<Probe, ProbePolicy, Recorder>;
using ProbeBus = EventBus<Probe, ProbePolicy, Recorder>;

TEST_CASE("A newer progress event replaces the pending one of its subject and goes to the end", "[events][queue]")
{
    ProbeQueue queue(64);
    queue.offer(progress(0, 1));
    queue.offer(progress(1, 1));
    queue.offer(progress(0, 2));
    const auto taken = drain(queue);
    REQUIRE(taken.size() == 2);
    CHECK(taken[0].sequence == 2);
    CHECK(taken[0].subject == 1);
    CHECK(taken[1].sequence == 3);
    CHECK(taken[1].value == 2);
}

TEST_CASE("A fact is never replaced, and progress of the same subject after it is queued behind it", "[events][queue]")
{
    ProbeQueue queue(64);
    queue.offer(fact(1));
    queue.offer(progress(0, 1));
    queue.offer(fact(2));
    queue.offer(progress(0, 2));
    const auto taken = drain(queue);
    REQUIRE(taken.size() == 3);
    CHECK(taken[0].value == 1);
    CHECK(taken[1].value == 2);
    CHECK(taken[2].sequence == 4);
}

TEST_CASE("A queue that overflows is emptied and holds one event that counts what was lost", "[events][queue]")
{
    ProbeQueue queue(64);
    for (int index = 0; index < 64; ++index) { CHECK_FALSE(queue.offer(fact(index))); }
    CHECK(queue.size() == 64);
    CHECK(queue.offer(fact(64)));
    REQUIRE(queue.size() == 1);
    queue.offer(fact(65));
    const auto taken = drain(queue);
    REQUIRE(taken.size() == 2);
    CHECK(taken[0].kind == Probe::Kind::missed);
    CHECK(taken[0].lost == 65);
    CHECK(taken[0].sequence == 66);
    CHECK(taken[1].sequence == 67);
}

TEST_CASE("A second overflow adds to the event that counts and makes no second one", "[events][queue]")
{
    ProbeQueue queue(64);
    for (int index = 0; index < 129; ++index) { queue.offer(fact(index)); }
    const auto taken = drain(queue);
    REQUIRE(taken.size() == 1);
    CHECK(taken[0].kind == Probe::Kind::missed);
    CHECK(taken[0].lost == 129);
    CHECK(taken[0].sequence == 131);
}

TEST_CASE("A replacement never counts as a loss and cannot fill the queue", "[events][queue]")
{
    ProbeQueue queue(4);
    for (int index = 0; index < 1000; ++index) { CHECK_FALSE(queue.offer(progress(0, index))); }
    const auto taken = drain(queue);
    REQUIRE(taken.size() == 1);
    CHECK(taken[0].value == 999);
    CHECK(taken[0].sequence == 1000);
}

TEST_CASE("The end is queued past the capacity, once, and nothing is accepted after it", "[events][queue]")
{
    ProbeQueue queue(2);
    queue.offer(fact(1));
    queue.offer(fact(2));
    CHECK(queue.end());
    CHECK_FALSE(queue.end());
    CHECK_FALSE(queue.offer(fact(3)));
    const auto taken = drain(queue);
    REQUIRE(taken.size() == 3);
    CHECK(taken[2].kind == Probe::Kind::ended);
    CHECK(taken[2].sequence == 3);
    CHECK(queue.ended());
}

TEST_CASE("A queue of capacity zero holds one event", "[events][queue]")
{
    ProbeQueue queue(0);
    CHECK_FALSE(queue.offer(fact(1)));
    CHECK(queue.offer(fact(2)));
    CHECK(queue.size() == 1);
}

TEST_CASE("The dispatcher delivers in order and ends once, last", "[events][dispatcher]")
{
    const auto recorder = std::make_shared<Recorder>();
    ProbeDispatcher dispatcher(recorder, quiet(), 64);
    for (int index = 1; index <= 10; ++index) { dispatcher.offer(fact(index)); }
    dispatcher.end();
    dispatcher.wait_until_finished();
    const auto events = recorder->events();
    REQUIRE(events.size() == 11);
    for (std::size_t index = 0; index < 10; ++index) { CHECK(events[index].value == static_cast<int>(index) + 1); }
    CHECK(events[10].kind == Probe::Kind::ended);
    CHECK_FALSE(dispatcher.active());
    dispatcher.offer(fact(99));
    CHECK(recorder->events().size() == 11);
}

TEST_CASE("A slow receiver does not hold up the one that offers, and the overflow reaches it as one count", "[events][dispatcher]")
{
    const auto recorder = std::make_shared<Recorder>();
    recorder->hold();
    ProbeDispatcher dispatcher(recorder, quiet(), 8);
    dispatcher.offer(fact(0));
    REQUIRE(recorder->wait_entered());
    for (int index = 1; index <= 20; ++index) { dispatcher.offer(fact(index)); }
    recorder->release();
    REQUIRE(recorder->wait_for_count(5));
    dispatcher.end();
    dispatcher.wait_until_finished();
    const auto events = recorder->events();
    REQUIRE(events.size() == 6);
    CHECK(events[0].value == 0);
    CHECK(events[1].kind == Probe::Kind::missed);
    CHECK(events[1].lost == 17);
    CHECK(events[2].value == 18);
    CHECK(events[3].value == 19);
    CHECK(events[4].value == 20);
    CHECK(events[5].kind == Probe::Kind::ended);
}

TEST_CASE("A receiver that cancels its own subscription is not called again and nothing deadlocks", "[events][dispatcher]")
{
    const auto recorder = std::make_shared<Recorder>();
    ProbeDispatcher dispatcher(recorder, quiet(), 64);
    recorder->on_event([&](const Probe&) { dispatcher.cancel(); });
    dispatcher.offer(fact(1));
    dispatcher.offer(fact(2));
    REQUIRE(recorder->wait_for_count(1));
    dispatcher.wait_until_finished();
    CHECK_FALSE(dispatcher.active());
    CHECK(recorder->events().size() == 1);
}

TEST_CASE("A receiver that destroys the dispatcher that serves it lets its thread end alone", "[events][dispatcher]")
{
    const auto recorder = std::make_shared<Recorder>();
    auto dispatcher = std::make_unique<ProbeDispatcher>(recorder, quiet(), 64);
    std::promise<void> destroyed;
    std::promise<void> offered;
    std::shared_future<void> offer_returned = offered.get_future().share();
    recorder->on_event([&](const Probe&) {
        offer_returned.wait();
        dispatcher.reset();
        destroyed.set_value();
    });
    dispatcher->offer(fact(1));
    offered.set_value();
    REQUIRE(destroyed.get_future().wait_for(10s) == std::future_status::ready);
    CHECK(dispatcher == nullptr);
    REQUIRE(recorder->wait_for_count(1));
}

TEST_CASE("Cancelling from another thread waits for the call under way, and no call follows", "[events][dispatcher]")
{
    const auto recorder = std::make_shared<Recorder>();
    recorder->hold();
    ProbeDispatcher dispatcher(recorder, quiet(), 64);
    dispatcher.offer(fact(1));
    REQUIRE(recorder->wait_entered());
    dispatcher.offer(fact(2));
    std::atomic<bool> cancelled{false};
    // Numbered, to show the call ends before the cancel returns.
    std::atomic<int> ticks{0};
    std::atomic<int> ended_at{0};
    std::atomic<int> returned_at{0};
    recorder->on_event([&](const Probe&) { ended_at = ++ticks; });
    std::atomic<bool> calling{false};
    std::thread canceller([&] {
        calling = true;
        dispatcher.cancel();
        returned_at = ++ticks;
        cancelled = true;
    });
    REQUIRE(qvn::testing::eventually([&] { return calling.load(); }));
    recorder->release();
    canceller.join();
    CHECK(cancelled.load());
    CHECK(returned_at.load() > ended_at.load());
    CHECK(recorder->events().size() == 1);
    CHECK_FALSE(dispatcher.active());
}

TEST_CASE("A cancelled subscription is not told that it ended", "[events][dispatcher]")
{
    const auto recorder = std::make_shared<Recorder>();
    ProbeDispatcher dispatcher(recorder, quiet(), 64);
    dispatcher.cancel();
    dispatcher.end();
    dispatcher.offer(fact(1));
    dispatcher.cancel();
    CHECK(recorder->events().empty());
}

TEST_CASE("A subscription with no receiver is not active and takes nothing", "[events][dispatcher]")
{
    ProbeDispatcher dispatcher(nullptr, quiet(), 64);
    CHECK_FALSE(dispatcher.active());
    dispatcher.offer(fact(1));
    dispatcher.end();
    dispatcher.wait_until_finished();
}

TEST_CASE("The bus offers an event only to the subscriptions whose filter takes it, and numbers only those", "[events][bus]")
{
    ProbeBus bus(quiet(), 8, 64);
    const auto facts = std::make_shared<Recorder>();
    const auto everything = std::make_shared<Recorder>();
    const auto only_facts = bus.subscribe(facts, [](const Probe& event) { return event.kind == Probe::Kind::fact; });
    const auto all = bus.subscribe(everything, {});
    REQUIRE(only_facts.has_value());
    REQUIRE(all.has_value());
    bus.publish(progress(0, 1));
    bus.publish(fact(2));
    bus.close();
    const auto taken = facts->events();
    REQUIRE(taken.size() == 2);
    CHECK(taken[0].sequence == 1);
    CHECK(taken[0].value == 2);
    CHECK(everything->events().size() == 3);
}

TEST_CASE("The bus refuses a subscription past its limit and gives the place back when one is cancelled or destroyed", "[events][bus]")
{
    ProbeBus bus(quiet(), 2, 64);
    auto first = bus.subscribe(std::make_shared<Recorder>(), {});
    auto second = bus.subscribe(std::make_shared<Recorder>(), {});
    REQUIRE(first.has_value());
    REQUIRE(second.has_value());
    const auto refused = bus.subscribe(std::make_shared<Recorder>(), {});
    REQUIRE_FALSE(refused.has_value());
    CHECK(refused.error() == SubscribeRefusal::full);
    CHECK(bus.subscriptions() == 2);
    (*first)->cancel();
    CHECK(bus.subscriptions() == 1);
    auto third = bus.subscribe(std::make_shared<Recorder>(), {});
    REQUIRE(third.has_value());
    second->reset();
    CHECK(bus.subscriptions() == 1);
    CHECK(bus.subscribe(std::make_shared<Recorder>(), {}).has_value());
}

TEST_CASE("A closed bus ends every subscription once and refuses a new one", "[events][bus]")
{
    ProbeBus bus(quiet(), 8, 64);
    const auto recorder = std::make_shared<Recorder>();
    const auto subscription = bus.subscribe(recorder, {});
    REQUIRE(subscription.has_value());
    bus.publish(fact(1));
    bus.close();
    bus.close();
    const auto events = recorder->events();
    REQUIRE(events.size() == 2);
    CHECK(events[1].kind == Probe::Kind::ended);
    const auto refused = bus.subscribe(std::make_shared<Recorder>(), {});
    REQUIRE_FALSE(refused.has_value());
    CHECK(refused.error() == SubscribeRefusal::closed);
}

TEST_CASE("A receiver that publishes from inside a call does not deadlock the bus", "[events][bus]")
{
    ProbeBus bus(quiet(), 8, 64);
    const auto recorder = std::make_shared<Recorder>();
    const auto subscription = bus.subscribe(recorder, [](const Probe& event) { return event.kind != Probe::Kind::progress; });
    REQUIRE(subscription.has_value());
    std::atomic<int> republished{0};
    recorder->on_event([&](const Probe& event) {
        if (event.value == 1 && republished++ == 0) { bus.publish(fact(2)); }
        (void)bus.subscriptions();
    });
    bus.publish(fact(1));
    REQUIRE(recorder->wait_for_count(2));
    bus.close();
}

TEST_CASE("A subscription destroyed while another thread publishes neither crashes nor deadlocks", "[events][bus]")
{
    ProbeBus bus(quiet(), 64, 64);
    std::atomic<bool> stop{false};
    std::thread publisher([&] {
        for (int index = 0; !stop.load(); ++index) { bus.publish(progress(index % 3, index)); }
    });
    for (int round = 0; round < 50; ++round) {
        auto subscription = bus.subscribe(std::make_shared<Recorder>(), {});
        REQUIRE(subscription.has_value());
        std::this_thread::yield();
        subscription->reset();
    }
    stop = true;
    publisher.join();
    bus.close();
    CHECK(bus.subscriptions() == 0);
}

TEST_CASE("Concurrent publishers give each subscription strictly increasing numbers", "[events][bus]")
{
    ProbeBus bus(quiet(), 8, 4096);
    const auto recorder = std::make_shared<Recorder>();
    const auto subscription = bus.subscribe(recorder, {});
    REQUIRE(subscription.has_value());
    constexpr int publishers = 4;
    constexpr int each = 200;
    std::vector<std::thread> threads;
    for (int thread = 0; thread < publishers; ++thread) {
        threads.emplace_back([&] {
            for (int index = 0; index < each; ++index) { bus.publish(fact(index)); }
        });
    }
    for (auto& thread : threads) { thread.join(); }
    bus.close();
    const auto events = recorder->events();
    REQUIRE(events.size() == static_cast<std::size_t>(publishers * each) + 1);
    for (std::size_t index = 1; index < events.size(); ++index) { CHECK(events[index].sequence > events[index - 1].sequence); }
    CHECK(events.back().kind == Probe::Kind::ended);
}

TEST_CASE("A thread the system refuses leaves a subscription that never started, and the bus refuses it as unavailable", "[events][dispatcher]")
{
    std::atomic<int> attempts{0};
    const ThreadLauncher refusing = [&attempts](std::function<void()>) -> std::thread {
        ++attempts;
        throw std::system_error(std::make_error_code(std::errc::resource_unavailable_try_again));
    };
    const auto recorder = std::make_shared<Recorder>();
    ProbeBus bus(quiet(), 8, 64, refusing);
    const auto refused = bus.subscribe(recorder, {});
    REQUIRE_FALSE(refused.has_value());
    CHECK(refused.error() == SubscribeRefusal::unavailable);
    CHECK(attempts.load() == 1);
    CHECK(bus.subscriptions() == 0);

    ProbeDispatcher dispatcher(recorder, quiet(), 64, refusing);
    CHECK_FALSE(dispatcher.started());
    CHECK_FALSE(dispatcher.active());
    dispatcher.offer(fact(1));
    dispatcher.end();
    dispatcher.wait_until_finished();
    dispatcher.cancel();
    CHECK(recorder->events().empty());
}

TEST_CASE("A refused thread does not take a place of the bus, so the next subscription is served", "[events][bus]")
{
    std::atomic<bool> refuse{true};
    const ThreadLauncher flaky = [&refuse](std::function<void()> body) -> std::thread {
        if (refuse.load()) { throw std::system_error(std::make_error_code(std::errc::resource_unavailable_try_again)); }
        return launch_system_thread(std::move(body));
    };
    ProbeBus bus(quiet(), 1, 64, flaky);
    CHECK_FALSE(bus.subscribe(std::make_shared<Recorder>(), {}).has_value());
    refuse = false;
    const auto served = bus.subscribe(std::make_shared<Recorder>(), {});
    CHECK(served.has_value());
    CHECK(bus.subscriptions() == 1);
}

TEST_CASE("The observer of the bus hears each subscription that was made and none that was refused", "[events][bus][observer]")
{
    std::atomic<int> heard{0};
    std::atomic<int> attempts{0};
    std::atomic<bool> refuse{false};
    const ThreadLauncher flaky = [&](std::function<void()> body) -> std::thread {
        ++attempts;
        if (refuse.load()) { throw std::system_error(std::make_error_code(std::errc::resource_unavailable_try_again)); }
        return launch_system_thread(std::move(body));
    };
    ProbeBus bus(quiet(), 2, 64, flaky, [&heard] { ++heard; });
    const auto first = bus.subscribe(std::make_shared<Recorder>(), {});
    const auto second = bus.subscribe(std::make_shared<Recorder>(), {});
    REQUIRE(first.has_value());
    REQUIRE(second.has_value());
    CHECK(heard.load() == 2);
    const auto full = bus.subscribe(std::make_shared<Recorder>(), {});
    REQUIRE_FALSE(full.has_value());
    CHECK(heard.load() == 2);
    (*first)->cancel();
    refuse = true;
    const auto unavailable = bus.subscribe(std::make_shared<Recorder>(), {});
    REQUIRE_FALSE(unavailable.has_value());
    CHECK(unavailable.error() == SubscribeRefusal::unavailable);
    CHECK(attempts.load() == 3);
    CHECK(heard.load() == 2);
    refuse = false;
    const auto again = bus.subscribe(std::make_shared<Recorder>(), {});
    REQUIRE(again.has_value());
    CHECK(heard.load() == 3);
    bus.close();
    const auto closed = bus.subscribe(std::make_shared<Recorder>(), {});
    REQUIRE_FALSE(closed.has_value());
    CHECK(closed.error() == SubscribeRefusal::closed);
    CHECK(heard.load() == 3);
}

TEST_CASE("The observer is called with no lock of the bus held, so it may ask the bus, publish and subscribe again", "[events][bus][observer]")
{
    std::optional<ProbeBus> bus;
    std::atomic<std::size_t> counted{0};
    std::atomic<int> depth{0};
    std::atomic<int> calls{0};
    std::shared_ptr<Recorder> inner;
    // Held, so the inner subscription stays active.
    std::shared_ptr<ProbeBus::Dispatcher> held;
    bus.emplace(quiet(), 8, 64, launch_system_thread, [&] {
        ++calls;
        counted = bus->subscriptions();
        bus->publish(fact(7));
        if (depth.fetch_add(1) == 0) {
            auto again = bus->subscribe(inner, {});
            if (again) { held = std::move(*again); }
        }
    });
    inner = std::make_shared<Recorder>();
    const auto outer = bus->subscribe(std::make_shared<Recorder>(), {});
    REQUIRE(outer.has_value());
    CHECK(calls.load() == 2);
    CHECK(counted.load() == 2);
    REQUIRE(held != nullptr);
    CHECK(held->active());
    REQUIRE(inner->wait_for_count(1));
    CHECK(held->active());
    CHECK(inner->events().front().value == 7);
}

TEST_CASE("An observer that throws is logged, and the subscription it announced is served all the same", "[events][bus][observer]")
{
    const auto diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();
    ProbeBus bus(diagnostics, 8, 64, launch_system_thread, [] { throw std::runtime_error("observer"); });
    const auto recorder = std::make_shared<Recorder>();
    const auto subscription = bus.subscribe(recorder, {});
    REQUIRE(subscription.has_value());
    CHECK(diagnostics->count(DiagnosticLevel::warning, "events.observer_fault") == 1);
    bus.publish(fact(3));
    REQUIRE(recorder->wait_for_count(1));
    CHECK(recorder->events().front().value == 3);
    CHECK(bus.subscriptions() == 1);
}

TEST_CASE("Subscriptions made from many threads at once are each announced once", "[events][bus][observer][race]")
{
    std::atomic<int> heard{0};
    ProbeBus bus(quiet(), 64, 64, launch_system_thread, [&heard] { ++heard; });
    std::vector<std::shared_ptr<ProbeBus::Dispatcher>> kept(16);
    std::latch start(16);
    {
        std::vector<std::jthread> threads;
        for (std::size_t each = 0; each < kept.size(); ++each) {
            threads.emplace_back([&, each] {
                start.arrive_and_wait();
                auto made = bus.subscribe(std::make_shared<Recorder>(), {});
                if (made) { kept[each] = *made; }
            });
        }
    }
    CHECK(heard.load() == 16);
    CHECK(bus.subscriptions() == 16);
}

TEST_CASE("A queue full of facts and one progress takes a newer progress in the place of the old one without overflowing", "[events][queue]")
{
    ProbeQueue queue(4);
    CHECK_FALSE(queue.offer(fact(1)));
    CHECK_FALSE(queue.offer(fact(2)));
    CHECK_FALSE(queue.offer(fact(3)));
    CHECK_FALSE(queue.offer(progress(0, 1)));
    CHECK(queue.size() == 4);
    CHECK_FALSE(queue.offer(progress(0, 2)));
    REQUIRE(queue.size() == 4);
    const auto taken = drain(queue);
    CHECK(taken.back().kind == Probe::Kind::progress);
    CHECK(taken.back().value == 2);
    CHECK(taken.back().sequence == 5);
}

namespace {

/// @brief A policy whose marker can fail to be made.
struct FailingMissedPolicy : ProbePolicy {
    /// @brief Makes the marker, or throws when a case says so.
    /// @param count The events lost.
    /// @param number The number of the event.
    /// @return The event.
    /// @exception std::bad_alloc The case asked for a failure.
    [[nodiscard]] static Probe missed(std::uint64_t count, std::uint64_t number)
    {
        if (fail) { throw std::bad_alloc(); }
        return ProbePolicy::missed(count, number);
    }
    /// @brief Whether the marker fails.
    static inline bool fail = false;
};

} // namespace

TEST_CASE("An overflow whose marker cannot be made leaves the queue as it was and takes no number", "[events][queue]")
{
    EventQueue<Probe, FailingMissedPolicy> queue(3);
    CHECK_FALSE(queue.offer(fact(1)));
    CHECK_FALSE(queue.offer(fact(2)));
    CHECK_FALSE(queue.offer(fact(3)));
    FailingMissedPolicy::fail = true;
    CHECK_THROWS_AS(queue.offer(fact(4)), std::bad_alloc);
    FailingMissedPolicy::fail = false;
    REQUIRE(queue.size() == 3);
    CHECK(queue.offer(fact(5)));
    const auto taken = [&] {
        std::vector<Probe> all;
        while (auto event = queue.take()) { all.push_back(*event); }
        return all;
    }();
    REQUIRE(taken.size() == 1);
    CHECK(taken[0].kind == Probe::Kind::missed);
    CHECK(taken[0].lost == 4);
    // The failed offer took no number.
    CHECK(taken[0].sequence == 5);
}

TEST_CASE("An overflow whose marker cannot be made keeps the progress and the facts in their order, and a later replacement still finds them", "[events][queue]")
{
    EventQueue<Probe, FailingMissedPolicy> queue(3);
    CHECK_FALSE(queue.offer(progress(1, 1)));
    CHECK_FALSE(queue.offer(fact(10)));
    CHECK_FALSE(queue.offer(progress(2, 1)));
    FailingMissedPolicy::fail = true;
    CHECK_THROWS_AS(queue.offer(progress(3, 1)), std::bad_alloc);
    FailingMissedPolicy::fail = false;
    REQUIRE(queue.size() == 3);

    CHECK_FALSE(queue.offer(progress(1, 2)));
    const auto taken = drain(queue);
    REQUIRE(taken.size() == 3);
    CHECK(taken[0].kind == Probe::Kind::fact);
    CHECK(taken[0].sequence == 2);
    CHECK(taken[1].subject == 2);
    CHECK(taken[1].sequence == 3);
    CHECK(taken[2].subject == 1);
    CHECK(taken[2].value == 2);
    // The failed offer took no number.
    CHECK(taken[2].sequence == 4);
}

namespace {

/// @brief A policy where subject zero replaces every pending progress.
struct SweepPolicy : ProbePolicy {
    /// @brief Tells whether a newer event replaces a pending one.
    /// @param older The pending event.
    /// @param newer The new event.
    /// @return `true` for progress of one subject, or when the newer one is about subject zero.
    [[nodiscard]] static bool replaces(const Probe& older, const Probe& newer) noexcept
    {
        return older.kind == Probe::Kind::progress && newer.kind == Probe::Kind::progress && (newer.subject == 0 || older.subject == newer.subject);
    }
};

static_assert(EventPolicy<SweepPolicy, Probe>);

} // namespace

TEST_CASE("An event that replaces several pending events at other places removes each, and the others keep their order and numbers", "[events][queue]")
{
    SECTION("The replaced events are spread among the facts")
    {
        EventQueue<Probe, SweepPolicy> queue(8);
        CHECK_FALSE(queue.offer(progress(1, 1)));
        CHECK_FALSE(queue.offer(fact(10)));
        CHECK_FALSE(queue.offer(progress(2, 1)));
        CHECK_FALSE(queue.offer(fact(11)));
        CHECK_FALSE(queue.offer(progress(3, 1)));
        CHECK_FALSE(queue.offer(fact(12)));
        CHECK_FALSE(queue.offer(progress(0, 9)));
        const auto taken = drain(queue);
        REQUIRE(taken.size() == 4);
        CHECK(taken[0].value == 10);
        CHECK(taken[0].sequence == 2);
        CHECK(taken[1].value == 11);
        CHECK(taken[1].sequence == 4);
        CHECK(taken[2].value == 12);
        CHECK(taken[2].sequence == 6);
        CHECK(taken[3].value == 9);
        CHECK(taken[3].sequence == 7);
    }
    SECTION("The replaced events are the first, the second and the last of a full queue, which does not overflow")
    {
        EventQueue<Probe, SweepPolicy> queue(4);
        CHECK_FALSE(queue.offer(progress(1, 1)));
        CHECK_FALSE(queue.offer(progress(2, 1)));
        CHECK_FALSE(queue.offer(fact(10)));
        CHECK_FALSE(queue.offer(progress(3, 1)));
        REQUIRE(queue.size() == 4);
        CHECK_FALSE(queue.offer(progress(0, 9)));
        const auto taken = drain(queue);
        REQUIRE(taken.size() == 2);
        CHECK(taken[0].value == 10);
        CHECK(taken[0].sequence == 3);
        CHECK(taken[1].value == 9);
        CHECK(taken[1].sequence == 5);
    }
    SECTION("Every pending event is replaced")
    {
        EventQueue<Probe, SweepPolicy> queue(2);
        CHECK_FALSE(queue.offer(progress(1, 1)));
        CHECK_FALSE(queue.offer(progress(2, 1)));
        CHECK_FALSE(queue.offer(progress(0, 9)));
        const auto taken = drain(queue);
        REQUIRE(taken.size() == 1);
        CHECK(taken[0].value == 9);
        CHECK(taken[0].sequence == 3);
    }
    SECTION("A newer progress of another subject replaces none of them")
    {
        EventQueue<Probe, SweepPolicy> queue(8);
        CHECK_FALSE(queue.offer(progress(1, 1)));
        CHECK_FALSE(queue.offer(progress(0, 5)));
        CHECK_FALSE(queue.offer(progress(2, 1)));
        const auto taken = drain(queue);
        REQUIRE(taken.size() == 2);
        CHECK(taken[0].value == 5);
        CHECK(taken[1].subject == 2);
    }
}

TEST_CASE("A subscription that falls behind again and again is told once a minute with its count, the first at once", "[events][dispatcher][logging]")
{
    const auto diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();
    const auto recorder = std::make_shared<Recorder>();
    recorder->hold();
    ProbeDispatcher dispatcher(recorder, diagnostics, 2);
    dispatcher.offer(fact(0));
    REQUIRE(recorder->wait_entered());
    for (int round = 0; round < 12; ++round) { dispatcher.offer(fact(round + 1)); }
    CHECK(diagnostics->count(DiagnosticLevel::warning, "events.lagged") == 1);
    CHECK(diagnostics->last_message("events.lagged").find("1 time") != std::string::npos);
    recorder->release();
    dispatcher.end();
    dispatcher.wait_until_finished();
}

TEST_CASE("The bus writes what it does at each level: a subscription at Debug, a refusal past the limit and a filter that throws at Warning", "[events][bus][logging]")
{
    const auto diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();
    ProbeBus bus(diagnostics, 1, 64);
    const auto recorder = std::make_shared<Recorder>();
    const auto kept = bus.subscribe(recorder, [](const Probe& event) -> bool {
        if (event.value == 13) { throw std::runtime_error("filter"); }
        return true;
    });
    REQUIRE(kept.has_value());
    CHECK(diagnostics->count(DiagnosticLevel::debug, "events.subscribed") == 1);
    CHECK_FALSE(bus.subscribe(std::make_shared<Recorder>(), {}).has_value());
    CHECK(diagnostics->count(DiagnosticLevel::warning, "events.limit") == 1);
    bus.publish(fact(12));
    bus.publish(fact(13));
    bus.publish(fact(14));
    CHECK(diagnostics->count(DiagnosticLevel::warning, "events.filter_fault") == 1);
    bus.close();
    const auto events = recorder->events();
    REQUIRE(events.size() == 3);
    CHECK(events[0].value == 12);
    CHECK(events[1].value == 14);
    CHECK(events[2].kind == Probe::Kind::ended);
}

TEST_CASE("A receiver that closes the bus from its own thread ends the others and the bus is still closed once", "[events][bus]")
{
    ProbeBus bus(quiet(), 8, 64);
    const auto closing = std::make_shared<Recorder>();
    const auto other = std::make_shared<Recorder>();
    std::atomic<bool> closed{false};
    closing->on_event([&](const Probe& probe) {
        if (probe.kind != Probe::Kind::fact || probe.value != 2) { return; }
        bus.close();
        closed = true;
    });
    const auto first = bus.subscribe(closing, {});
    const auto second = bus.subscribe(other, {});
    REQUIRE(first.has_value());
    REQUIRE(second.has_value());
    bus.publish(fact(1));
    REQUIRE(other->wait_for_count(1));
    // The close may or may not precede the others.
    bus.publish(fact(2));
    REQUIRE(qvn::testing::eventually([&] { return closed.load(); }));
    REQUIRE(qvn::testing::eventually([&] { return other->events().back().kind == Probe::Kind::ended; }));
    const auto events = other->events();
    CHECK(events.front().value == 1);
    CHECK(events.size() <= 3);
    CHECK_FALSE(bus.subscribe(std::make_shared<Recorder>(), {}).has_value());
}

TEST_CASE("The last reference to a receiver dropped on the thread of the dispatcher destroys it there, once", "[events][dispatcher]")
{
    struct Counting final {
        explicit Counting(std::atomic<int>& destroyed, std::atomic<std::thread::id>& where) : destroyed_(destroyed), where_(where) {}
        ~Counting() { ++destroyed_; where_ = std::this_thread::get_id(); }
        void deliver(const Probe&) noexcept {}
        std::atomic<int>& destroyed_;
        std::atomic<std::thread::id>& where_;
    };
    std::atomic<int> destroyed{0};
    std::atomic<std::thread::id> where{};
    {
        auto receiver = std::make_shared<Counting>(destroyed, where);
        EventDispatcher<Probe, ProbePolicy, Counting> dispatcher(receiver, quiet(), 8);
        receiver.reset();
        dispatcher.offer(fact(1));
        dispatcher.end();
        dispatcher.wait_until_finished();
        REQUIRE(qvn::testing::eventually([&] { return destroyed.load() == 1; }));
        CHECK(where.load() != std::this_thread::get_id());
    }
    CHECK(destroyed.load() == 1);
}

TEST_CASE("A cancel that races the end leaves one outcome: the receiver hears the end or nothing, and no call follows the cancel", "[events][dispatcher][race]")
{
    for (int round = 0; round < 200; ++round) {
        const auto recorder = std::make_shared<Recorder>();
        ProbeDispatcher dispatcher(recorder, quiet(), 8);
        dispatcher.offer(fact(round));
        std::latch go(2);
        std::jthread ender([&] {
            go.arrive_and_wait();
            dispatcher.end();
        });
        go.arrive_and_wait();
        dispatcher.cancel();
        const auto heard = recorder->events().size();
        ender.join();
        CHECK(recorder->events().size() == heard);
        CHECK(recorder->events().size() <= 2);
    }
}

namespace {

/// @brief An event whose move can fail.
struct Flaky {
    /// @brief Makes an event of no subject.
    Flaky() = default;

    /// @brief Makes an event of a subject.
    /// @param who The subject.
    explicit Flaky(int who) : subject(who) {}

    Flaky(const Flaky&) = default;
    Flaky& operator=(const Flaky&) = default;

    /// @brief Takes the content of another event, or throws when a case says so.
    /// @param other The event.
    /// @exception std::bad_alloc The case asked for a failure.
    Flaky(Flaky&& other) : sequence(other.sequence), subject(other.subject)
    {
        if (explode) { throw std::bad_alloc(); }
    }
    Flaky& operator=(Flaky&&) = default;

    /// @brief The number the queue gave the event.
    std::uint64_t sequence = 0;
    /// @brief What the event is about.
    int subject = 0;
    /// @brief Whether a move throws.
    static inline bool explode = false;
};

/// @brief The rules of the queue of flaky events.
struct FlakyPolicy {
    /// @brief Tells whether a newer event replaces a pending one.
    /// @param older The pending event.
    /// @param newer The new event.
    /// @return `true` for two events of one subject.
    [[nodiscard]] static bool replaces(const Flaky& older, const Flaky& newer) noexcept { return older.subject == newer.subject; }

    /// @brief Writes the number of an event into it.
    /// @param event The event.
    /// @param number The number.
    static void stamp(Flaky& event, std::uint64_t number) noexcept { event.sequence = number; }

    /// @brief Makes the marker of the events lost.
    /// @param number The number of the event.
    /// @return The event.
    [[nodiscard]] static Flaky missed(std::uint64_t, std::uint64_t number)
    {
        Flaky marker(-1);
        marker.sequence = number;
        return marker;
    }
    /// @brief Makes the event that ends the subscription.
    /// @param number The number of the event.
    /// @return The event.
    [[nodiscard]] static Flaky ended(std::uint64_t number) { return missed(0, number); }

    /// @brief Reads the count a marker holds; a flaky marker holds none.
    /// @return Nothing.
    [[nodiscard]] static std::optional<std::uint64_t> missed_count(const Flaky&) noexcept { return std::nullopt; }
};

static_assert(EventPolicy<FlakyPolicy, Flaky>);

} // namespace

TEST_CASE("An event that cannot be placed leaves the events it would replace, and takes no number", "[events][queue]")
{
    EventQueue<Flaky, FlakyPolicy> queue(3);
    CHECK_FALSE(queue.offer(Flaky(1)));
    CHECK_FALSE(queue.offer(Flaky(2)));
    Flaky::explode = true;
    CHECK_THROWS_AS(queue.offer(Flaky(1)), std::bad_alloc);
    Flaky::explode = false;

    REQUIRE(queue.size() == 2);
    const auto first = queue.take();
    const auto second = queue.take();
    REQUIRE(first.has_value());
    REQUIRE(second.has_value());
    CHECK(first->subject == 1);
    CHECK(first->sequence == 1);
    CHECK(second->subject == 2);
    CHECK(queue.offer(Flaky(1)) == false);
    // The failed offer took no number.
    CHECK(queue.take()->sequence == 3);
}

TEST_CASE("An end that cannot be queued leaves the queue as it was, not ended and with no number taken", "[events][queue]")
{
    EventQueue<Flaky, FlakyPolicy> queue(3);
    CHECK_FALSE(queue.offer(Flaky(1)));
    Flaky::explode = true;
    CHECK_THROWS_AS(queue.end(), std::bad_alloc);
    Flaky::explode = false;

    CHECK_FALSE(queue.ended());
    CHECK_FALSE(queue.offer(Flaky(2)));
    REQUIRE(queue.end());
    CHECK(queue.ended());
    CHECK_FALSE(queue.end());
    CHECK_FALSE(queue.offer(Flaky(3)));
    const auto first = queue.take();
    const auto second = queue.take();
    const auto last = queue.take();
    REQUIRE(first.has_value());
    REQUIRE(second.has_value());
    REQUIRE(last.has_value());
    CHECK(first->sequence == 1);
    CHECK(second->sequence == 2);
    // The failed end took no number.
    CHECK(last->sequence == 3);
    CHECK_FALSE(queue.take().has_value());
}

namespace {

/// @brief Keeps the numbers of the flaky events it hears.
class FlakyReceiver final {
public:
    /// @brief Takes an event.
    /// @param event The event.
    void deliver(const Flaky& event) noexcept
    {
        const std::scoped_lock lock(mutex_);
        numbers_.push_back(event.sequence);
        changed_.notify_all();
    }

    /// @brief Waits until some events were heard.
    /// @param count The number of events.
    /// @return `true` if that many came within ten seconds; otherwise, `false`.
    bool wait_for_count(std::size_t count)
    {
        std::unique_lock lock(mutex_);
        return changed_.wait_for(lock, 10s, [&] { return numbers_.size() >= count; });
    }

    /// @brief Gets the numbers heard.
    /// @return The numbers, in order.
    [[nodiscard]] std::vector<std::uint64_t> numbers() const
    {
        const std::scoped_lock lock(mutex_);
        return numbers_;
    }

private:
    /// @brief Guards the numbers.
    mutable std::mutex mutex_;
    /// @brief Signalled when an event is heard.
    std::condition_variable changed_;
    /// @brief The numbers heard.
    std::vector<std::uint64_t> numbers_;
};

} // namespace

TEST_CASE("An event that no subscription can queue is an error line for each, the bus goes on, and no number is taken", "[events][bus]")
{
    auto diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();
    EventBus<Flaky, FlakyPolicy, FlakyReceiver> bus(diagnostics, 4, 8);
    const auto first_receiver = std::make_shared<FlakyReceiver>();
    const auto second_receiver = std::make_shared<FlakyReceiver>();
    const auto first = bus.subscribe(first_receiver, {});
    const auto second = bus.subscribe(second_receiver, {});
    REQUIRE(first.has_value());
    REQUIRE(second.has_value());
    bus.publish(Flaky(1));
    REQUIRE(first_receiver->wait_for_count(1));
    REQUIRE(second_receiver->wait_for_count(1));

    Flaky::explode = true;
    bus.publish(Flaky(2));
    Flaky::explode = false;
    CHECK(diagnostics->count(DiagnosticLevel::error, "events.offer_fault") == 2);

    bus.publish(Flaky(3));
    REQUIRE(first_receiver->wait_for_count(2));
    REQUIRE(second_receiver->wait_for_count(2));
    // The failed publish took no number.
    CHECK(first_receiver->numbers() == std::vector<std::uint64_t>{1, 2});
    CHECK(second_receiver->numbers() == std::vector<std::uint64_t>{1, 2});
    CHECK(bus.subscriptions() == 2);
}

TEST_CASE("A bus closed while a subscription is full and slow delivers the count of what was lost and then the end, with numbers that agree", "[events][bus][race]")
{
    ProbeBus bus(quiet(), 4, 3);
    const auto recorder = std::make_shared<Recorder>();
    recorder->hold();
    const auto subscription = bus.subscribe(recorder, {});
    REQUIRE(subscription.has_value());
    bus.publish(fact(1));
    REQUIRE(recorder->wait_entered());
    for (int value = 2; value <= 7; ++value) { bus.publish(fact(value)); }
    std::atomic<bool> closing{false};
    std::jthread closer;
    // Frees the receiver before the closer is joined.
    struct Release {
        Recorder& recorder;
        ~Release() { recorder.release(); }
    } const release{*recorder};
    closer = std::jthread([&] {
        closing = true;
        bus.close();
    });
    REQUIRE(qvn::testing::eventually([&] { return closing.load(); }));
    recorder->release();
    closer.join();

    const auto events = recorder->events();
    REQUIRE(events.size() == 5);
    CHECK(events[0].value == 1);
    CHECK(events[0].sequence == 1);
    CHECK(events[1].kind == Probe::Kind::missed);
    CHECK(events[1].lost == 4);
    CHECK(events[1].sequence == 6);
    // The gap between numbers is the count told.
    CHECK(events[1].sequence - events[0].sequence - 1 == events[1].lost);
    CHECK(events[2].value == 6);
    CHECK(events[2].sequence == 7);
    CHECK(events[3].value == 7);
    CHECK(events[3].sequence == 8);
    CHECK(events[4].kind == Probe::Kind::ended);
    CHECK(events[4].sequence == 9);
}

TEST_CASE("Subscriptions made and cancelled by many threads at once never exceed the limit and each gives its place back", "[events][bus][race]")
{
    constexpr std::size_t limit = 4;
    constexpr int workers = 6;
    constexpr int rounds = 100;
    ProbeBus bus(quiet(), limit, 8);
    std::atomic<int> admitted{0};
    std::atomic<int> refused{0};
    std::atomic<int> above{0};
    {
        std::vector<std::jthread> threads;
        for (int worker = 0; worker < workers; ++worker) {
            threads.emplace_back([&] {
                for (int round = 0; round < rounds; ++round) {
                    const auto made = bus.subscribe(std::make_shared<Recorder>(), {});
                    if (!made) {
                        ++refused;
                        continue;
                    }
                    ++admitted;
                    bus.publish(fact(round));
                    if (bus.subscriptions() > limit) { ++above; }
                    if (round % 2 == 0) { (*made)->cancel(); }
                }
            });
        }
    }

    CHECK(above.load() == 0);
    CHECK(admitted.load() + refused.load() == workers * rounds);
    CHECK(admitted.load() > 0);
    CHECK(bus.subscriptions() == 0);
    // A place is free again.
    CHECK(bus.subscribe(std::make_shared<Recorder>(), {}).has_value());
}