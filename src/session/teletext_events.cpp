#include "session/teletext_events.hpp"

#include <algorithm>
#include <utility>
#include <variant>

#include "application/handled_exception.hpp"

namespace qvn::session {

namespace {

using qvntuner::TeletextEndReason;
using qvntuner::TeletextEvent;

/// @brief Gets the reason a subscription gives for the end of the session of its channel.
/// @param end Why the session ended.
/// @return The reason of the public interface; a session that went idle cannot hold a subscription, so it counts as stopped.
TeletextEndReason reason_of(application::teletext::TeletextSessionEnd end) noexcept
{
    using application::teletext::TeletextSessionEnd;
    switch (end) {
    case TeletextSessionEnd::source_ended: return TeletextEndReason::source_ended;
    case TeletextSessionEnd::too_slow: return TeletextEndReason::too_slow;
    case TeletextSessionEnd::silent: return TeletextEndReason::silent;
    case TeletextSessionEnd::idle:
    case TeletextSessionEnd::stopped: return TeletextEndReason::stopped;
    case TeletextSessionEnd::failed: return TeletextEndReason::failed;
    }
    std::unreachable();
}

/// @brief Makes the address of a page that a cache holds.
/// @param key The key of the page.
/// @return The address, or nothing for a magazine outside 1 to 8, which no page of a cache has but a cache that is wrong may give.
std::optional<qvntuner::TeletextAddress> address_of(const application::teletext::TeletextPageKey& key)
{
    return qvntuner::TeletextAddress::from_parts(key.magazine, key.page);
}

/// @brief Names a reason for the log.
/// @param reason The reason.
/// @return The name, with static storage.
std::string_view name_of(TeletextEndReason reason) noexcept
{
    switch (reason) {
    case TeletextEndReason::source_ended: return "source ended";
    case TeletextEndReason::too_slow: return "too slow";
    case TeletextEndReason::silent: return "silent";
    case TeletextEndReason::stopped: return "stopped";
    case TeletextEndReason::failed: return "failed";
    }
    std::unreachable();
}

} // namespace

bool TeletextEventPolicy::replaces(const TeletextEvent& older, const TeletextEvent& newer) noexcept
{
    const auto* before = std::get_if<qvntuner::TeletextPageStored>(&older.body);
    const auto* after = std::get_if<qvntuner::TeletextPageStored>(&newer.body);
    return before != nullptr && after != nullptr && before->address == after->address && before->subcode == after->subcode;
}

TeletextEvent TeletextEventPolicy::missed(std::uint64_t count, std::uint64_t sequence)
{
    return TeletextEvent{sequence, qvntuner::TeletextMissed{count}};
}

TeletextEvent TeletextEventPolicy::ended(std::uint64_t sequence)
{
    return TeletextEvent{sequence, qvntuner::TeletextEnded{TeletextEndReason::stopped}};
}

std::optional<std::uint64_t> TeletextEventPolicy::missed_count(const TeletextEvent& event) noexcept
{
    if (const auto* lost = std::get_if<qvntuner::TeletextMissed>(&event.body)) { return lost->missed; }
    return std::nullopt;
}

void TeletextReceiver::deliver(const TeletextEvent& event) noexcept
{
    delivering_.store(std::this_thread::get_id());
    if (std::holds_alternative<qvntuner::TeletextEnded>(event.body)) {
        sink_->deliver(TeletextEvent{event.sequence, qvntuner::TeletextEnded{reason_->load()}});
    } else {
        sink_->deliver(event);
    }
    delivering_.store(std::thread::id{});
}

std::expected<std::shared_ptr<TeletextSubscription>, application::SubscribeRefusal> TeletextSubscription::start(application::teletext::TeletextLease lease,
    const qvntuner::TeletextFeed& feed, std::shared_ptr<qvntuner::TeletextSink> sink, const application::SteadyClock& clock,
    std::shared_ptr<application::Diagnostics> diagnostics, const application::ThreadLauncher& launcher)
{
    auto reason = std::make_shared<std::atomic<TeletextEndReason>>(TeletextEndReason::stopped);
    auto receiver = std::make_shared<TeletextReceiver>(std::move(sink), reason);
    auto dispatcher = std::make_shared<TeletextDispatcher>(receiver, diagnostics, queue_capacity, launcher);
    if (!dispatcher->started()) { return std::unexpected(application::SubscribeRefusal::unavailable); }
    std::shared_ptr<TeletextSubscription> subscription(
        new TeletextSubscription(std::move(lease), feed, clock, diagnostics, std::move(reason), std::move(receiver), std::move(dispatcher)));
    try {
        subscription->reader_ = launcher([raw = subscription.get()] { raw->run(); });
    } catch (...) {
        diagnostics->warning("teletext.subscription_thread", "The thread of a teletext subscription could not be made.");
        return std::unexpected(application::SubscribeRefusal::unavailable);
    }
    diagnostics->debug("teletext.subscription_started", "A teletext subscription was made.");
    return subscription;
}

TeletextSubscription::TeletextSubscription(application::teletext::TeletextLease lease, qvntuner::TeletextFeed feed, const application::SteadyClock& clock,
    std::shared_ptr<application::Diagnostics> diagnostics, std::shared_ptr<std::atomic<TeletextEndReason>> reason, std::shared_ptr<TeletextReceiver> receiver,
    std::shared_ptr<TeletextDispatcher> dispatcher)
    : lease_(std::move(lease)), feed_(std::move(feed)), diagnostics_(std::move(diagnostics)), reason_(std::move(reason)), receiver_(std::move(receiver)),
      dispatcher_(std::move(dispatcher)), seen_((*lease_)->cache().sequence())
{
    if (const auto* cues = std::get_if<qvntuner::TeletextSubtitleCues>(&feed_)) {
        follower_.emplace((*lease_)->cache(), cues->address.magazine(), cues->address.page(), clock);
    }
}

TeletextSubscription::~TeletextSubscription()
{
    stopping_ = true;
    dispatcher_->cancel();
    const std::scoped_lock lock(join_mutex_);
    if (reader_.joinable()) { reader_.join(); }
}

void TeletextSubscription::cancel() noexcept
{
    diagnostics_->trace("teletext.subscription_cancelled", "A teletext subscription was cancelled.");
    stopping_ = true;
    dispatcher_->cancel();
    // A sink that cancels itself leaves the reader to end.
    if (receiver_->delivering_here()) { return; }
    const std::scoped_lock lock(join_mutex_);
    if (reader_.joinable()) { reader_.join(); }
}

void TeletextSubscription::close() noexcept
{
    diagnostics_->debug("teletext.subscription_closed", "A teletext subscription was ended with its session.");
    closing_ = true;
    if (!receiver_->delivering_here()) {
        const std::scoped_lock lock(join_mutex_);
        if (reader_.joinable()) { reader_.join(); }
    }
    dispatcher_->wait_until_finished();
}

void TeletextSubscription::run()
{
    try {
        const auto& cache = (*lease_)->cache();
        while (!stopping_) {
            if (closing_) {
                dispatcher_->end();
                break;
            }
            const bool changed = cache.wait_for_change(seen_, patience);
            if (stopping_ || closing_) { continue; }
            if (changed) {
                const auto previous = seen_;
                auto changes = cache.changes_after(previous);
                seen_ = changes.sequence;
                if (changes.missed) {
                    const auto first = changes.changes.empty() ? changes.sequence + 1 : changes.changes.front().sequence;
                    const auto lost = std::max<std::uint64_t>(first - previous - 1, 1);
                    diagnostics_->warning("teletext.subscription_lagged", "A teletext subscription fell behind the cache and lost {} changes.", lost);
                    dispatcher_->offer(TeletextEventPolicy::missed(lost, 0));
                }
                publish(changes);
            } else if (cache.closed()) {
                finish();
                break;
            } else if (follower_) {
                follower_->idle();
                publish_cues();
            }
        }
    } catch (...) {
        diagnostics_->warning("teletext.subscription_failed", "A teletext subscription stopped: {}.", application::HandledException().text());
        reason_->store(TeletextEndReason::failed);
        dispatcher_->end();
    }
    // The use of the session is given back at once.
    lease_.reset();
}

void TeletextSubscription::publish(const application::teletext::TeletextChanges& changes)
{
    if (follower_) {
        follower_->apply(changes);
        publish_cues();
        return;
    }
    for (const auto& change : changes.changes) {
        const auto address = address_of(change.key);
        if (!address) {
            // A bad key must not end the subscription.
            diagnostics_->debug("teletext.key_dropped", "A change of the cache named a magazine outside 1 to 8 and was dropped.");
            continue;
        }
        dispatcher_->offer(TeletextEvent{0, qvntuner::TeletextPageStored{*address, change.key.subcode, change.sequence}});
    }
}

void TeletextSubscription::publish_cues()
{
    for (const auto& cue : follower_->take()) {
        dispatcher_->offer(TeletextEvent{0, qvntuner::TeletextCueShown{cue.start_pts, cue.duration_ticks, cue.lines}});
    }
}

void TeletextSubscription::finish()
{
    if (follower_) {
        follower_->close();
        publish_cues();
    }
    // The session sets its end after closing the cache.
    constexpr std::chrono::seconds settle{1};
    const auto& session = **lease_;
    if (session.wait_until_finished(settle)) {
        if (const auto end = session.end()) { reason_->store(reason_of(*end)); }
    }
    diagnostics_->debug("teletext.subscription_ended", "A teletext subscription ended: {}.", name_of(reason_->load()));
    dispatcher_->end();
}

std::optional<TeletextSubscriptions::Reservation> TeletextSubscriptions::reserve()
{
    // Declared first: a last holder is destroyed after unlock.
    std::vector<std::shared_ptr<TeletextSubscription>> seen;
    const std::scoped_lock lock(mutex_);
    prune(seen);
    if (closed_ || held_.size() + reserved_ >= most) { return std::nullopt; }
    ++reserved_;
    return Reservation(*this);
}

bool TeletextSubscriptions::add(Reservation place, const std::shared_ptr<TeletextSubscription>& subscription)
{
    const std::scoped_lock lock(mutex_);
    // The place is spent here, recorded or not.
    place.owner_ = nullptr;
    --reserved_;
    if (closed_) { return false; }
    held_.push_back(subscription);
    return true;
}

void TeletextSubscriptions::give_back() noexcept
{
    const std::scoped_lock lock(mutex_);
    --reserved_;
}

void TeletextSubscriptions::close() noexcept
{
    std::vector<std::shared_ptr<TeletextSubscription>> ending;
    {
        const std::scoped_lock lock(mutex_);
        closed_ = true;
        for (const auto& each : held_) {
            if (auto alive = each.lock()) { ending.push_back(std::move(alive)); }
        }
        held_.clear();
    }
    // No lock held: a sink may call back.
    for (const auto& each : ending) { each->close(); }
}

void TeletextSubscriptions::prune(std::vector<std::shared_ptr<TeletextSubscription>>& seen)
{
    std::erase_if(held_, [&seen](const std::weak_ptr<TeletextSubscription>& each) {
        auto alive = each.lock();
        const bool gone = !alive || !alive->active();
        if (alive) { seen.push_back(std::move(alive)); }
        return gone;
    });
}

} // namespace qvn::session