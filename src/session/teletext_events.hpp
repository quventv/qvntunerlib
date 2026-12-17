#pragma once

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>
#include <vector>

#include "application/diagnostics.hpp"
#include "application/event_dispatcher.hpp"
#include "application/steady_clock.hpp"
#include "application/teletext/subtitle_follower.hpp"
#include "application/teletext/teletext_sessions.hpp"
#include "qvntuner/teletext.hpp"

namespace qvn::session {

/// @brief The rules of the queue of a subscription to the teletext of a channel.
struct TeletextEventPolicy {
    /// @brief Tells whether a newer event makes a pending one obsolete: a page stored again, since the page itself is read from the channel.
    /// @param older The pending event.
    /// @param newer The new event.
    /// @return True when both say that the same transmission of the same page was stored.
    [[nodiscard]] static bool replaces(const qvntuner::TeletextEvent& older, const qvntuner::TeletextEvent& newer) noexcept;

    /// @brief Writes the number of an event into it.
    /// @param event The event.
    /// @param sequence The number.
    static void stamp(qvntuner::TeletextEvent& event, std::uint64_t sequence) noexcept { event.sequence = sequence; }

    /// @brief Makes the event that says how many events were lost.
    /// @param count The events lost.
    /// @param sequence The number of the event.
    /// @return The event.
    [[nodiscard]] static qvntuner::TeletextEvent missed(std::uint64_t count, std::uint64_t sequence);

    /// @brief Makes the event that says that none follows; the receiver writes the reason the subscription knows into it.
    /// @param sequence The number of the event.
    /// @return The event.
    [[nodiscard]] static qvntuner::TeletextEvent ended(std::uint64_t sequence);

    /// @brief Gives the events a value stands for when it says that events were lost.
    /// @param event The event.
    /// @return The count, or nothing for any other event.
    [[nodiscard]] static std::optional<std::uint64_t> missed_count(const qvntuner::TeletextEvent& event) noexcept;
};

static_assert(application::EventPolicy<TeletextEventPolicy, qvntuner::TeletextEvent>);

/// @brief Hands the events of a subscription to the sink the caller gave, and puts into the last one the reason the subscription ended for.
class TeletextReceiver final {
public:
    /// @brief Wraps a sink.
    /// @param sink The sink; not null.
    /// @param reason Holds why the subscription ended; it is read when the last event is delivered.
    TeletextReceiver(std::shared_ptr<qvntuner::TeletextSink> sink, std::shared_ptr<const std::atomic<qvntuner::TeletextEndReason>> reason) noexcept
        : sink_(std::move(sink)), reason_(std::move(reason))
    {
    }

    /// @brief Hands an event to the sink, and writes the reason the subscription ended for into the last one.
    /// @param event The event, valid during the call only.
    void deliver(const qvntuner::TeletextEvent& event) noexcept;

    /// @brief Tells whether the calling thread is the one that is delivering an event now.
    /// @return True from inside the sink.
    [[nodiscard]] bool delivering_here() const noexcept { return delivering_.load() == std::this_thread::get_id(); }

private:
    /// @brief The sink of the caller.
    std::shared_ptr<qvntuner::TeletextSink> sink_;
    /// @brief Why the subscription ended.
    std::shared_ptr<const std::atomic<qvntuner::TeletextEndReason>> reason_;
    /// @brief The thread that is delivering an event now, or none.
    std::atomic<std::thread::id> delivering_{};
};

/// @brief The dispatcher of the events of one subscription to teletext.
using TeletextDispatcher = application::EventDispatcher<qvntuner::TeletextEvent, TeletextEventPolicy, TeletextReceiver>;

/// @brief Follows the teletext of one channel for a sink: reads the cache of its session on a thread of its own and queues what it finds for the
/// thread that delivers.
/// @details The subscription holds one use of the session of the channel until it ends, so the channel stays open. It ends when the session of the
/// channel ends, when it is cancelled or when the session of the library is destroyed.
class TeletextSubscription final : public application::Subscribed {
public:
    /// @brief The most events a queue holds before it is emptied.
    static constexpr std::size_t queue_capacity = 64;
    /// @brief How long the thread that reads the cache waits for a change, which is also how soon it notices a cancellation.
    static constexpr std::chrono::milliseconds patience{50};

    /// @brief Starts a subscription.
    /// @param lease The use of the session of the channel; the subscription releases it when it ends.
    /// @param feed What to deliver.
    /// @param sink Receives the events; not null.
    /// @param clock Measures the time a subtitle waits for the page that ends it; it must outlive the subscription.
    /// @param diagnostics Takes the lines of the subscription.
    /// @param launcher Starts the threads; a thread the system refuses leaves no subscription.
    /// @return The subscription, or `application::SubscribeRefusal::unavailable` when a thread could not be made.
    [[nodiscard]] static std::expected<std::shared_ptr<TeletextSubscription>, application::SubscribeRefusal> start(application::teletext::TeletextLease lease,
        const qvntuner::TeletextFeed& feed, std::shared_ptr<qvntuner::TeletextSink> sink, const application::SteadyClock& clock,
        std::shared_ptr<application::Diagnostics> diagnostics, const application::ThreadLauncher& launcher = application::launch_system_thread);

    TeletextSubscription(const TeletextSubscription&) = delete;
    TeletextSubscription& operator=(const TeletextSubscription&) = delete;

    /// @brief Cancels the subscription and waits for its thread.
    ~TeletextSubscription() override;

    /// @inheritdoc
    void cancel() noexcept override;

    /// @inheritdoc
    [[nodiscard]] bool active() const noexcept override { return dispatcher_->active(); }

    /// @brief Ends the subscription because the session of the library goes away, and waits until its last event was delivered.
    /// @details The sink receives `TeletextEnded` with the reason `stopped`. Called from the sink, it returns at once.
    void close() noexcept;

private:
    /// @brief Holds the parts of a subscription that `start` made.
    /// @param lease The use of the session of the channel.
    /// @param feed What to deliver.
    /// @param clock Measures the time a subtitle waits for the page that ends it.
    /// @param diagnostics Takes the lines of the subscription.
    /// @param reason Holds why the subscription ended.
    /// @param receiver Hands the events to the sink.
    /// @param dispatcher Queues the events for the thread that delivers.
    TeletextSubscription(application::teletext::TeletextLease lease, qvntuner::TeletextFeed feed, const application::SteadyClock& clock,
        std::shared_ptr<application::Diagnostics> diagnostics, std::shared_ptr<std::atomic<qvntuner::TeletextEndReason>> reason,
        std::shared_ptr<TeletextReceiver> receiver, std::shared_ptr<TeletextDispatcher> dispatcher);

    /// @brief Reads the cache on the thread of the subscription until it is cancelled or ended.
    void run();

    /// @brief Offers the changes of the cache as events, or as cues when the feed is a subtitle.
    /// @param changes The changes since the last reading.
    void publish(const application::teletext::TeletextChanges& changes);

    /// @brief Offers the cues the follower has ready.
    void publish_cues();

    /// @brief Ends the subscription because the session of its channel ended.
    void finish();

    /// @brief The use of the session of the channel; given back when the thread ends.
    std::optional<application::teletext::TeletextLease> lease_;
    /// @brief What to deliver.
    qvntuner::TeletextFeed feed_;
    /// @brief Makes cues out of the pages of a subtitle service.
    std::optional<application::teletext::TeletextSubtitleFollower> follower_;
    /// @brief Takes the lines of the subscription.
    std::shared_ptr<application::Diagnostics> diagnostics_;
    /// @brief Why the subscription ended.
    std::shared_ptr<std::atomic<qvntuner::TeletextEndReason>> reason_;
    /// @brief Hands the events to the sink.
    std::shared_ptr<TeletextReceiver> receiver_;
    /// @brief Queues the events for the thread that delivers.
    std::shared_ptr<TeletextDispatcher> dispatcher_;
    /// @brief The sequence of the cache the last reading reached.
    std::uint64_t seen_;
    /// @brief Set when the subscription is cancelled.
    std::atomic<bool> stopping_{false};
    /// @brief Set when the session of the library ends the subscription.
    std::atomic<bool> closing_{false};
    /// @brief Serializes the joins of the thread.
    std::mutex join_mutex_;
    /// @brief The thread that reads the cache.
    std::thread reader_;
};

/// @brief Keeps the subscriptions to teletext of a session, up to a limit, so that the session ends them before it is destroyed.
class TeletextSubscriptions final {
public:
    /// @brief The most subscriptions a session serves at once.
    static constexpr std::size_t most = 8;

    /// @brief A place for one subscription, held from before it is made until it is recorded; it gives itself back if it is not.
    class Reservation final {
    public:
        /// @brief Takes the place of another reservation.
        /// @param other The reservation, which holds none afterwards.
        Reservation(Reservation&& other) noexcept : owner_(std::exchange(other.owner_, nullptr)) {}

        Reservation(const Reservation&) = delete;
        Reservation& operator=(const Reservation&) = delete;
        Reservation& operator=(Reservation&&) = delete;

        /// @brief Gives the place back when it was not recorded.
        ~Reservation() { if (owner_ != nullptr) { owner_->give_back(); } }

    private:
        friend class TeletextSubscriptions;

        /// @brief Holds a place already counted.
        /// @param owner The registry that counted it.
        explicit Reservation(TeletextSubscriptions& owner) noexcept : owner_(&owner) {}

        /// @brief The registry the place goes back to, or null once it was spent.
        TeletextSubscriptions* owner_;
    };

    /// @brief Takes a place before the lease and the thread of a subscription are paid for, so that the check and the taking are one step.
    /// @return The place, or nothing when `most` are active or reserved or the registry was closed.
    [[nodiscard]] std::optional<Reservation> reserve();

    /// @brief Records a subscription in the place that was reserved for it.
    /// @param place The reservation, which is spent.
    /// @param subscription The subscription.
    /// @return False when the registry was closed meanwhile, which leaves it unrecorded.
    [[nodiscard]] bool add(Reservation place, const std::shared_ptr<TeletextSubscription>& subscription);

    /// @brief Ends every subscription and refuses later ones; each sink has its last event when this returns, unless the call is made from a sink.
    void close() noexcept;

private:
    /// @brief Drops the subscriptions that ended or were destroyed; the lock is held.
    /// @param seen Receives the subscriptions looked at, which the caller releases after it released the lock.
    void prune(std::vector<std::shared_ptr<TeletextSubscription>>& seen);
    /// @brief Gives back a place that was reserved and never used.
    void give_back() noexcept;

    /// @brief Guards the places and the subscriptions.
    std::mutex mutex_;
    /// @brief The places reserved and not yet recorded.
    std::size_t reserved_ = 0;
    /// @brief The subscriptions recorded, held weakly.
    std::vector<std::weak_ptr<TeletextSubscription>> held_;
    /// @brief Whether the registry was closed.
    bool closed_ = false;
};

} // namespace qvn::session