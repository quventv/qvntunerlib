#pragma once

#include <algorithm>
#include <concepts>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <expected>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

#include "application/diagnostics.hpp"
#include "application/rate_window.hpp"

namespace qvn::application {

/// @brief Names what a dispatcher needs of the thing that receives its events: a `deliver` that takes an event and never throws.
/// @details The receiver is a template parameter, not a base class the library defines, so the public `Sink<TEvent>` of the interface
/// can be the receiver as it stands: this layer never names a public header, and the interface does not repeat an abstract class that
/// is already written here. A receiver is called from the thread of the dispatcher that serves it, never from two threads at once for
/// one subscription; it may call back into the library and may cancel its own subscription.
/// @tparam TReceiver The receiver.
/// @tparam TEvent The type of event.
template <class TReceiver, class TEvent>
concept EventReceiver = requires(TReceiver& receiver, const TEvent& event) {
    { receiver.deliver(event) } noexcept;
};

/// @brief Names what a kind of event needs to know of its values to be queued: which pending value a newer one replaces, how the
/// numbering is written into a value, and the two values the queue makes itself.
/// @tparam Policy The class that states it.
/// @tparam TEvent The type of event.
template <class Policy, class TEvent>
concept EventPolicy = requires(TEvent& event, const TEvent& older, const TEvent& newer, std::uint64_t number) {
    /// @brief Whether `newer` makes the pending `older` obsolete: the same subject, and `older` states progress and no fact.
    { Policy::replaces(older, newer) } noexcept -> std::same_as<bool>;
    /// @brief Writes the number of the event into it.
    { Policy::stamp(event, number) } noexcept;
    /// @brief Makes the event that says how many were lost, with its number.
    { Policy::missed(number, number) } -> std::same_as<TEvent>;
    /// @brief Makes the event that says that none follows, with its number.
    { Policy::ended(number) } -> std::same_as<TEvent>;
    /// @brief Gives the events a value stands for when it says that events were lost, and nothing for any other value.
    { Policy::missed_count(older) } noexcept -> std::same_as<std::optional<std::uint64_t>>;
};

/// @brief Holds the events of one subscription that wait to be delivered: the queue and its rules, with no thread.
/// @details A newer event replaces the pending ones it makes obsolete and goes to the end of the queue. When the queue is full it
/// is emptied and one event that says how many were lost takes its place; an overflow while such an event waits adds to it. The end
/// of the subscription is queued past the capacity, once, and nothing is accepted after it. Every event the queue makes or accepts
/// takes the next number, so a gap between two numbers delivered counts the events replaced.
/// @tparam TEvent The type of event; it moves without throwing when assigned, so that removing the replaced events cannot fail halfway.
/// @tparam Policy The rules of the kind of event.
template <class TEvent, EventPolicy<TEvent> Policy>
class EventQueue {
    static_assert(std::is_nothrow_move_assignable_v<TEvent>, "The events replaced are removed by moving the others over them, which must not throw.");

public:
    /// @brief Makes an empty queue.
    /// @param capacity The events it holds before it overflows; at least one.
    explicit EventQueue(std::size_t capacity) : capacity_(std::max<std::size_t>(capacity, 1)) {}

    /// @brief Accepts an event.
    /// @details Before the end the queue holds at most its capacity, so an event that finds it full replaces nothing: the replaced events
    /// are removed only after the new one is placed, and the overflow event is made before the queue is changed.
    /// @param event The event; its number is written into it.
    /// @return True when the queue overflowed and was emptied; false otherwise, also when the event was dropped for the end.
    /// @exception std::bad_alloc The queue could not grow; no number is taken then and the queue is as it was, replaced events included.
    bool offer(TEvent event)
    {
        if (ended_) { return false; }
        const std::uint64_t number = next_;
        Policy::stamp(event, number);
        const auto replaced = static_cast<std::size_t>(std::ranges::count_if(queue_, [&](const TEvent& pending) { return Policy::replaces(pending, event); }));
        if (queue_.size() - replaced < capacity_) {
            // Placed first, so that a failure changes nothing.
            queue_.push_back(std::move(event));
            const TEvent& incoming = queue_.back();
            const auto last = queue_.end() - 1;
            queue_.erase(std::remove_if(queue_.begin(), last, [&](const TEvent& pending) { return Policy::replaces(pending, incoming); }), last);
            next_ = number + 1;
            return false;
        }
        // Nothing is replaced here, since the queue never exceeds capacity.
        std::uint64_t lost = 1;
        for (const TEvent& pending : queue_) { lost += Policy::missed_count(pending).value_or(1); }
        // Built first, then put in place of the first event.
        TEvent missed = Policy::missed(lost, number + 1);
        queue_.front() = std::move(missed);
        queue_.erase(queue_.begin() + 1, queue_.end());
        next_ = number + 2;
        return true;
    }

    /// @brief Queues the end of the subscription behind what waits.
    /// @return True when it was queued; false when it already was.
    /// @exception std::bad_alloc The end could not be made or queued; the queue is as it was, with no number taken and not ended.
    bool end()
    {
        if (ended_) { return false; }
        // Placed first, so that a failure changes nothing.
        queue_.push_back(Policy::ended(next_));
        ended_ = true;
        ++next_;
        return true;
    }

    /// @brief Takes the event that waits longest.
    /// @return The event, or nothing when none waits.
    // GCC 16 reads a moved variant of vectors as uninitialized.
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wuninitialized"
#pragma GCC diagnostic ignored "-Wmaybe-uninitialized"
#endif
    [[nodiscard]] std::optional<TEvent> take()
    {
        if (queue_.empty()) { return std::nullopt; }
        TEvent event = std::move(queue_.front());
        queue_.pop_front();
        return std::optional<TEvent>(std::move(event));
    }
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic pop
#endif

    /// @brief Drops every event that waits.
    void clear() noexcept { queue_.clear(); }

    /// @brief Tells whether no event waits.
    /// @return True when none does.
    [[nodiscard]] bool empty() const noexcept { return queue_.empty(); }

    /// @brief Tells whether the end was queued.
    /// @return True when it was.
    [[nodiscard]] bool ended() const noexcept { return ended_; }

    /// @brief Gets the number of events that wait.
    /// @return The number.
    [[nodiscard]] std::size_t size() const noexcept { return queue_.size(); }

private:
    /// @brief The events the queue holds before it overflows.
    std::size_t capacity_;
    /// @brief The events that wait, the oldest first.
    std::deque<TEvent> queue_;
    std::uint64_t next_ = 1;
    bool ended_ = false;
};

/// @brief Starts the thread that runs a body; a test replaces it with one that fails.
using ThreadLauncher = std::function<std::thread(std::function<void()>)>;

/// @brief Starts a thread of the system.
/// @param body What the thread runs.
/// @return The thread.
/// @exception std::system_error The system refused a thread.
[[nodiscard]] inline std::thread launch_system_thread(std::function<void()> body) { return std::thread(std::move(body)); }

/// @brief What a subscription offers its holder, whatever kind of event it delivers.
/// @details The public subscription is one type for the events of a session and the pages of a teletext channel, whose dispatchers
/// are instances of one template for different events; this base lets it hold either without being a template itself.
class Subscribed {
public:
    /// @brief Destroys the subscription, which cancels it.
    virtual ~Subscribed() = default;

    /// @brief Disconnects the receiver.
    /// @details Called from another thread than the delivery one, it returns after the delivery under way has returned; called from
    /// the receiver, it returns at once and no call follows the one under way. Cancelling twice is not an error.
    virtual void cancel() noexcept = 0;

    /// @brief Tells whether the receiver may still be called.
    /// @return False once the subscription was cancelled or delivered its end.
    [[nodiscard]] virtual bool active() const noexcept = 0;

protected:
    /// @brief Only a derived class makes a subscription.
    Subscribed() = default;
    /// @brief Makes a subscription as a copy of another, for a derived class.
    /// @param other The subscription to copy.
    Subscribed(const Subscribed& other) = default;
    /// @brief Copies another subscription into this one, for a derived class.
    /// @param other The subscription to copy.
    /// @return This subscription.
    Subscribed& operator=(const Subscribed& other) = default;
};

/// @brief Delivers the events of one subscription to its receiver from a thread of its own, in order.
/// @details The state the thread uses is held apart and shared with it, so a receiver may destroy the dispatcher that serves it:
/// the thread, which cannot join itself, is detached and ends once the call under way returns. The receiver is called with no lock held.
/// @tparam TEvent The type of event.
/// @tparam Policy The rules of the kind of event.
/// @tparam TReceiver The receiver of the events.
template <class TEvent, EventPolicy<TEvent> Policy, EventReceiver<TEvent> TReceiver>
class EventDispatcher final : public Subscribed {
public:
    /// @brief The receiver of the events.
    using Receiver = TReceiver;

    /// @brief Starts the thread that delivers.
    /// @param receiver Where the events go; it is held until the subscription ends. A null receiver makes a subscription that is not active.
    /// @param diagnostics Takes the lines about the subscription; not null.
    /// @param capacity The events the queue holds before it overflows.
    /// @param launcher Starts the thread; a thread that cannot be made leaves a dispatcher that is not active, which `started` tells.
    EventDispatcher(std::shared_ptr<Receiver> receiver, std::shared_ptr<Diagnostics> diagnostics, std::size_t capacity,
        const ThreadLauncher& launcher = launch_system_thread)
        : core_(std::make_shared<Core>(std::move(receiver), std::move(diagnostics), capacity))
    {
        if (core_->receiver == nullptr) {
            core_->cancelled = true;
            return;
        }
        try {
            worker_ = launcher([core = core_] { run(*core); });
            started_ = true;
        } catch (...) {
            core_->cancelled = true;
            core_->diagnostics->warning("events.thread", "The thread of a subscription could not be made.");
        }
    }

    EventDispatcher(const EventDispatcher&) = delete;
    EventDispatcher& operator=(const EventDispatcher&) = delete;

    /// @brief Cancels the subscription and waits for the thread, which a receiver that destroys its own subscription leaves to end alone.
    ~EventDispatcher() override
    {
        cancel();
        if (!worker_.joinable()) { return; }
        if (worker_.get_id() == std::this_thread::get_id()) {
            worker_.detach();
        } else {
            worker_.join();
        }
    }

    /// @brief Tells whether the thread of the subscription was made.
    /// @return False for a subscription with no receiver or one whose thread the system refused.
    [[nodiscard]] bool started() const noexcept { return started_; }

    /// @brief Hands an event to the subscription.
    /// @param event The event.
    /// @exception std::bad_alloc The queue could not grow.
    void offer(TEvent event)
    {
        std::uint64_t reported = 0;
        {
            const std::scoped_lock lock(core_->mutex);
            if (core_->cancelled) { return; }
            if (core_->queue.offer(std::move(event))) {
                // The first is told at once, the rest are counted.
                ++core_->emptied;
                if (core_->lag_window.admit(RateWindow::Clock::now())) { reported = std::exchange(core_->emptied, 0); }
            }
            core_->wake.notify_one();
        }
        if (reported != 0) { core_->diagnostics->warning("events.lagged", "A subscription fell behind {} time(s) and its queue was emptied.", reported); }
    }

    /// @brief Queues the end of the subscription behind what waits, once, and lets the thread finish after delivering it.
    void end() noexcept
    {
        const std::scoped_lock lock(core_->mutex);
        if (core_->cancelled) { return; }
        try {
            if (core_->queue.end()) { core_->wake.notify_one(); }
        } catch (...) {
            core_->cancelled = true;
            core_->wake.notify_all();
            core_->diagnostics->error("events.end_fault", "The end of a subscription could not be queued; the subscription was cancelled.");
        }
    }

    /// @brief Waits until the receiver was given the end, or the subscription was cancelled and no delivery is under way.
    /// @details Called from the receiver it returns at once, since the receiver cannot wait for itself.
    void wait_until_finished() noexcept
    {
        std::unique_lock lock(core_->mutex);
        if (core_->worker == std::this_thread::get_id()) { return; }
        core_->idle.wait(lock, [&] { return core_->finished || (core_->cancelled && !core_->delivering); });
    }

    /// @inheritdoc
    void cancel() noexcept override
    {
        std::unique_lock lock(core_->mutex);
        core_->cancelled = true;
        core_->wake.notify_all();
        if (core_->worker == std::this_thread::get_id()) { return; }
        core_->idle.wait(lock, [&] { return !core_->delivering; });
    }

    /// @inheritdoc
    [[nodiscard]] bool active() const noexcept override
    {
        const std::scoped_lock lock(core_->mutex);
        return !core_->cancelled && !core_->finished;
    }

private:
    /// @brief What the thread and the dispatcher share.
    struct Core {
        /// @brief Makes the state of a subscription.
        /// @param to The receiver of the events.
        /// @param port Takes the lines about the subscription.
        /// @param capacity The events the queue holds before it overflows.
        Core(std::shared_ptr<Receiver> to, std::shared_ptr<Diagnostics> port, std::size_t capacity)
            : receiver(std::move(to)), diagnostics(std::move(port)), queue(capacity) {}

        /// @brief Guards every other member.
        std::mutex mutex;
        /// @brief Wakes the thread when an event is queued or the subscription is cancelled.
        std::condition_variable wake;
        /// @brief Wakes the callers that wait for a delivery to end.
        std::condition_variable idle;
        /// @brief Where the events go; released when the thread ends.
        std::shared_ptr<Receiver> receiver;
        /// @brief Takes the lines about the subscription.
        std::shared_ptr<Diagnostics> diagnostics;
        /// @brief The events that wait.
        EventQueue<TEvent, Policy> queue;
        /// @brief Paces the warning about a queue that was emptied.
        RateWindow lag_window{1, std::chrono::minutes(1)};
        /// @brief The times the queue was emptied since the last warning.
        std::uint64_t emptied = 0;
        /// @brief The thread that delivers.
        std::thread::id worker{};
        /// @brief Whether the subscription was cancelled.
        bool cancelled = false;
        /// @brief Whether the end was delivered.
        bool finished = false;
        /// @brief Whether the receiver is being called.
        bool delivering = false;
    };

    /// @brief Delivers the events of a subscription until it is cancelled or its end was delivered.
    /// @param core The state shared with the dispatcher.
    static void run(Core& core)
    {
        std::unique_lock lock(core.mutex);
        core.worker = std::this_thread::get_id();
        while (true) {
            core.wake.wait(lock, [&] { return core.cancelled || !core.queue.empty(); });
            if (core.cancelled) { break; }
            std::optional<TEvent> event = core.queue.take();
            if (!event.has_value()) { continue; }
            const bool last = core.queue.ended() && core.queue.empty();
            core.delivering = true;
            const std::shared_ptr<Receiver> receiver = core.receiver;
            lock.unlock();
            receiver->deliver(*event);
            lock.lock();
            core.delivering = false;
            core.idle.notify_all();
            if (last) { break; }
        }
        core.finished = true;
        std::shared_ptr<Receiver> released = std::move(core.receiver);
        core.idle.notify_all();
        lock.unlock();
        released.reset();
    }

    std::shared_ptr<Core> core_;
    std::thread worker_;
    bool started_ = false;
};

/// @brief Names why a subscription was refused.
enum class SubscribeRefusal {
    /// @brief The bus serves the most subscriptions it allows.
    full,
    /// @brief The bus was closed.
    closed,
    /// @brief The thread of the subscription could not be made.
    unavailable,
};

/// @brief Offers each event to the subscriptions that want it, up to a limit.
/// @details A subscription chooses the events it takes with a filter, applied before an event is queued, so an event it does not
/// take makes no number for it. The bus holds no subscription: whoever subscribed owns the dispatcher, and one that is destroyed
/// leaves the bus at once. Publishing takes the lock of the bus and then, briefly, that of one dispatcher; no receiver is called
/// under either.
/// @tparam TEvent The type of event.
/// @tparam Policy The rules of the kind of event.
/// @tparam TReceiver The receiver of the events.
template <class TEvent, EventPolicy<TEvent> Policy, EventReceiver<TEvent> TReceiver>
class EventBus {
public:
    /// @brief The dispatcher of one subscription.
    using Dispatcher = EventDispatcher<TEvent, Policy, TReceiver>;
    /// @brief The receiver of the events.
    using Receiver = typename Dispatcher::Receiver;
    /// @brief Tells whether an event goes to a subscription; it is called with the lock of the bus held, so it only reads the event.
    /// @details Each subscription holds a filter of its own, and the bus holds them all in one list, so the filter is type-erased rather
    /// than a template parameter, which would fix one filter type for every subscription. It is a copyable `std::function` and not a
    /// `std::move_only_function` because the library of Apple clang does not have the latter; a filter is a small value that a copy
    /// does not cost.
    using Filter = std::function<bool(const TEvent&)>;
    /// @brief Tells whoever produces the events that a subscription was made, so that it can start to produce them.
    using Observer = std::function<void()>;

    /// @brief Makes a bus with no subscription.
    /// @param diagnostics Takes the lines about the bus; not null.
    /// @param limit The subscriptions served at once.
    /// @param capacity The events the queue of a subscription holds before it overflows.
    /// @param launcher Starts the thread of each subscription.
    /// @param subscribed Called after each subscription that was made, with no lock of the bus held; empty calls nothing. It is the one
    /// place that learns of a subscription, whoever made it.
    EventBus(std::shared_ptr<Diagnostics> diagnostics, std::size_t limit, std::size_t capacity, ThreadLauncher launcher = launch_system_thread,
        Observer subscribed = {})
        : diagnostics_(std::move(diagnostics)), limit_(limit), capacity_(capacity), launcher_(std::move(launcher)), subscribed_(std::move(subscribed)) {}

    EventBus(const EventBus&) = delete;
    EventBus& operator=(const EventBus&) = delete;

    /// @brief Ends every subscription.
    ~EventBus() { close(); }

    /// @brief Starts a subscription.
    /// @param receiver Where the events go.
    /// @param filter Which events it takes; empty takes all.
    /// @return The dispatcher, which the caller owns, or why the subscription was refused.
    /// @exception std::bad_alloc The subscription could not be recorded.
    [[nodiscard]] std::expected<std::shared_ptr<Dispatcher>, SubscribeRefusal> subscribe(std::shared_ptr<Receiver> receiver, Filter filter)
    {
        auto made = admit(std::move(receiver), std::move(filter));
        if (made) { announce(); }
        return made;
    }

    /// @brief Offers an event to the subscriptions that take it.
    /// @param event The event.
    void publish(const TEvent& event) noexcept
    {
        std::vector<std::shared_ptr<Dispatcher>> targets;
        try {
            {
                const std::scoped_lock lock(mutex_);
                for (const Entry& entry : entries_) {
                    auto dispatcher = entry.dispatcher.lock();
                    if (dispatcher && takes(entry, event)) { targets.push_back(std::move(dispatcher)); }
                }
            }
        } catch (...) {
            diagnostics_->error("events.publish_fault", "The subscriptions that take an event could not be listed.");
        }
        for (const auto& dispatcher : targets) {
            try {
                dispatcher->offer(event);
            } catch (...) {
                diagnostics_->error("events.offer_fault", "An event could not be queued for one subscription.");
            }
        }
    }

    /// @brief Ends every subscription, waits until each has delivered its end, and refuses new ones.
    void close() noexcept
    {
        std::vector<std::shared_ptr<Dispatcher>> ending;
        try {
            const std::scoped_lock lock(mutex_);
            closed_ = true;
            for (const Entry& entry : entries_) {
                if (auto dispatcher = entry.dispatcher.lock()) { ending.push_back(std::move(dispatcher)); }
            }
            entries_.clear();
        } catch (...) {
            diagnostics_->error("events.close_fault", "The subscriptions could not be listed to be ended.");
        }
        for (const auto& dispatcher : ending) { dispatcher->end(); }
        for (const auto& dispatcher : ending) { dispatcher->wait_until_finished(); }
    }

    /// @brief Counts the subscriptions that are served.
    /// @return The number.
    [[nodiscard]] std::size_t subscriptions() const
    {
        std::vector<std::shared_ptr<Dispatcher>> seen;
        const std::scoped_lock lock(mutex_);
        for (const Entry& entry : entries_) {
            if (auto dispatcher = entry.dispatcher.lock(); dispatcher && dispatcher->active()) { seen.push_back(std::move(dispatcher)); }
        }
        return seen.size();
    }

private:
    /// @brief One subscription the bus offers events to.
    struct Entry {
        /// @brief The subscription, which the bus does not own.
        std::weak_ptr<Dispatcher> dispatcher;
        /// @brief Which events it takes; empty takes all.
        Filter filter;
    };

    /// @brief Records a subscription under the lock of the bus.
    /// @param receiver Where the events go.
    /// @param filter Which events it takes; empty takes all.
    /// @return The dispatcher, or why the subscription was refused.
    [[nodiscard]] std::expected<std::shared_ptr<Dispatcher>, SubscribeRefusal> admit(std::shared_ptr<Receiver> receiver, Filter filter)
    {
        // Declared first: destroyed after the lock is released.
        std::vector<std::shared_ptr<Dispatcher>> seen;
        const std::scoped_lock lock(mutex_);
        if (closed_) { return std::unexpected(SubscribeRefusal::closed); }
        std::erase_if(entries_, [&seen](const Entry& entry) {
            auto dispatcher = entry.dispatcher.lock();
            const bool gone = !dispatcher || !dispatcher->active();
            if (dispatcher) { seen.push_back(std::move(dispatcher)); }
            return gone;
        });
        if (entries_.size() >= limit_) {
            diagnostics_->warning("events.limit", "A subscription was refused: {} are served.", entries_.size());
            return std::unexpected(SubscribeRefusal::full);
        }
        auto dispatcher = std::make_shared<Dispatcher>(std::move(receiver), diagnostics_, capacity_, launcher_);
        if (!dispatcher->started()) { return std::unexpected(SubscribeRefusal::unavailable); }
        entries_.push_back(Entry{dispatcher, std::move(filter)});
        diagnostics_->debug("events.subscribed", "A subscription was made; {} are served.", entries_.size());
        return dispatcher;
    }

    /// @brief Tells the observer that a subscription was made; a fault of the observer is logged and goes no further.
    void announce() noexcept
    {
        if (!subscribed_) { return; }
        try {
            subscribed_();
        } catch (...) {
            diagnostics_->warning("events.observer_fault", "The observer of the subscriptions threw.");
        }
    }

    /// @brief Tells whether a subscription takes an event; a filter that throws skips that subscription for that event alone.
    /// @param entry The subscription.
    /// @param event The event.
    /// @return True when the subscription takes the event.
    [[nodiscard]] bool takes(const Entry& entry, const TEvent& event) const noexcept
    {
        if (!entry.filter) { return true; }
        try {
            return std::as_const(entry.filter)(event);
        } catch (...) {
            diagnostics_->warning("events.filter_fault", "The filter of a subscription threw, so it skipped the event.");
            return false;
        }
    }

    mutable std::mutex mutex_;
    std::shared_ptr<Diagnostics> diagnostics_;
    std::size_t limit_;
    std::size_t capacity_;
    ThreadLauncher launcher_;
    Observer subscribed_;
    std::vector<Entry> entries_;
    bool closed_ = false;
};

} // namespace qvn::application
