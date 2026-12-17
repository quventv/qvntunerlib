#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iterator>
#include <latch>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <system_error>
#include <thread>
#include <utility>
#include <variant>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "../application/teletext_service_stream.hpp"
#include "../application/teletext_session_fakes.hpp"
#include "../support/eventually.hpp"
#include "../support/manual_steady_clock.hpp"
#include "../support/recording_diagnostics.hpp"
#include "application/silent_diagnostics.hpp"
#include "application/steady_clock.hpp"
#include "session/teletext_events.hpp"

using namespace qvn;
using namespace std::chrono_literals;
using qvntuner::TeletextEvent;

namespace {

/// @brief The channel the cases subscribe to.
constexpr std::uint32_t channel = 7;

/// @brief The table of teletext sessions of a session, over scripted streams of a channel that carries teletext.
class Table final {
public:
    /// @brief Makes the table.
    /// @param limits The limits of the sessions.
    /// @param source The clock of the sessions and of the subscriptions; the clock of the system when none is given.
    explicit Table(testing::TeletextSessionLimits limits = {}, const application::SteadyClock* source = nullptr)
        : clock(source != nullptr ? *source : steady), sessions(streams, pids, clock, limits, observer, diagnostics)
    {
    }

    /// @brief The streams the sessions open.
    testing::ScriptedStreams streams;
    /// @brief The packet identifier of the teletext of the channel.
    testing::FixedPids pids;
    /// @brief The clock of the system.
    application::SystemSteadyClock steady;
    /// @brief The clock of the sessions.
    const application::SteadyClock& clock;
    /// @brief The diagnostics of the sessions.
    application::SilentDiagnostics diagnostics;
    /// @brief The observer of the sessions.
    testing::SilentSessionObserver observer;
    /// @brief The sessions.
    application::teletext::TeletextSessions sessions;

    /// @brief Subscribes to the channel with a sink.
    /// @param feed What the subscription is told.
    /// @param sink The sink.
    /// @return The subscription.
    [[nodiscard]] std::shared_ptr<session::TeletextSubscription> follow(const qvntuner::TeletextFeed& feed, std::shared_ptr<qvntuner::TeletextSink> sink)
    {
        return follow(feed, std::move(sink), std::make_shared<application::SilentDiagnostics>());
    }

    /// @brief Subscribes to the channel with a sink and the port the subscription writes its lines to.
    /// @param feed What the subscription is told.
    /// @param sink The sink.
    /// @param written The port the subscription writes to.
    /// @return The subscription.
    [[nodiscard]] std::shared_ptr<session::TeletextSubscription> follow(const qvntuner::TeletextFeed& feed, std::shared_ptr<qvntuner::TeletextSink> sink,
        std::shared_ptr<application::Diagnostics> written)
    {
        auto lease = sessions.acquire(channel);
        REQUIRE(lease);
        auto started = session::TeletextSubscription::start(std::move(*lease), feed, std::move(sink), clock, std::move(written));
        REQUIRE(started);
        return *started;
    }
};

/// @brief Keeps the events a subscription delivers, and can hold the delivery or act from inside the sink.
class Collector final : public qvntuner::TeletextSink {
public:
    /// @inheritdoc
    void deliver(const TeletextEvent& event) noexcept override
    {
        {
            std::unique_lock lock(mutex_);
            ++entered_;
            changed_.wait(lock, [this] { return !held_; });
        }
        if (action) { action(event); }
        {
            const std::scoped_lock lock(mutex_);
            events_.push_back(event);
        }
        changed_.notify_all();
    }

    /// @brief Makes a delivery wait until `release`.
    void hold()
    {
        const std::scoped_lock lock(mutex_);
        held_ = true;
    }

    /// @brief Lets the held deliveries go.
    void release()
    {
        {
            const std::scoped_lock lock(mutex_);
            held_ = false;
        }
        changed_.notify_all();
    }

    /// @brief Gets the events delivered so far.
    /// @return The events, in order.
    [[nodiscard]] std::vector<TeletextEvent> events()
    {
        const std::scoped_lock lock(mutex_);
        return events_;
    }

    /// @brief Counts the events delivered so far.
    /// @return The count.
    [[nodiscard]] std::size_t count() { return events().size(); }

    /// @brief Counts the events the dispatcher has handed over, the one a held sink waits on included.
    /// @return The count.
    [[nodiscard]] std::size_t entered()
    {
        const std::scoped_lock lock(mutex_);
        return entered_;
    }

    /// @brief What the sink does with each event before it keeps it.
    std::function<void(const TeletextEvent&)> action;

private:
    /// @brief Guards the fields.
    std::mutex mutex_;
    /// @brief Signals a change of the hold or of the events.
    std::condition_variable changed_;
    /// @brief The events delivered.
    std::vector<TeletextEvent> events_;
    /// @brief How many events were handed over.
    std::size_t entered_ = 0;
    /// @brief Whether a delivery waits.
    bool held_ = false;
};

/// @brief Picks the events that hold a body.
/// @tparam Body The body.
/// @param events The events.
/// @return The bodies, in order.
template <class Body>
std::vector<const Body*> bodies_of(const std::vector<TeletextEvent>& events)
{
    std::vector<const Body*> found;
    for (const auto& event : events) {
        if (const auto* body = std::get_if<Body>(&event.body)) { found.push_back(body); }
    }
    return found;
}

/// @brief Writes a transport stream of many pages, one transport packet each, for a queue to overflow on; a later part starts at `first`.
/// @param pid The packet identifier.
/// @param count The number of pages.
/// @param first The number of the first page.
/// @return The bytes.
std::vector<std::uint8_t> many_pages(std::uint16_t pid, unsigned count, unsigned first = 0)
{
    const testing::TeletextStreamBuilder stream;
    const testing::TeletextPageBuilder pages;
    std::vector<std::uint8_t> all;
    for (unsigned at = first; at < first + count; ++at) {
        const auto packets = stream.transport(pid, stream.pes({stream.unit(1, 0, pages.header_data(static_cast<std::uint8_t>(at), 0))}, true, 0, 90'000ULL * (at + 1)),
            static_cast<std::uint8_t>(at & 15));
        for (const auto& each : packets) { all.insert(all.end(), each.begin(), each.end()); }
    }
    return all;
}

/// @brief Writes the header of one more page, which is what completes the page before it: a page is stored when the next one begins.
/// @param pid The packet identifier.
/// @param magazine The magazine.
/// @param page The page.
/// @param counter The continuity counter.
/// @return The bytes.
std::vector<std::uint8_t> next_header(std::uint16_t pid, unsigned magazine, std::uint8_t page, std::uint8_t counter)
{
    const testing::TeletextStreamBuilder stream;
    const testing::TeletextPageBuilder pages;
    std::vector<std::uint8_t> all;
    for (const auto& each : stream.transport(pid, stream.pes({stream.unit(magazine, 0, pages.header_data(page, 0))}, true, 0, 900'000), counter)) {
        all.insert(all.end(), each.begin(), each.end());
    }
    return all;
}

/// @brief Appends the bytes of one stream to another.
/// @param first The first stream.
/// @param second The second.
/// @return The two, joined.
std::vector<std::uint8_t> joined(std::vector<std::uint8_t> first, const std::vector<std::uint8_t>& second)
{
    first.insert(first.end(), second.begin(), second.end());
    return first;
}

} // namespace

TEST_CASE("The pages a channel stores are told in the order they were stored, one number after another", "[session][teletext][subscription]")
{
    Table table;
    const auto sink = std::make_shared<Collector>();
    const auto subscription = table.follow(qvntuner::TeletextPageChanges{}, sink);
    table.streams.state_of(channel)->push(joined(testing::service_stream(testing::teletext_pid), next_header(testing::teletext_pid, 1, 0x12, 2)));
    REQUIRE(testing::eventually([&] { return bodies_of<qvntuner::TeletextPageStored>(sink->events()).size() >= 2; }));

    const auto events = sink->events();
    const auto stored = bodies_of<qvntuner::TeletextPageStored>(events);
    CHECK(stored[0]->address == qvntuner::TeletextAddress::from_parts(1, 0x10).value());
    CHECK(stored[1]->address == qvntuner::TeletextAddress::from_parts(1, 0x11).value());
    CHECK(stored[0]->change < stored[1]->change);
    for (std::size_t at = 1; at < events.size(); ++at) {
        CHECK(events[at].sequence == events[at - 1].sequence + 1);
    }
    subscription->cancel();
    CHECK_FALSE(subscription->active());
}

TEST_CASE("A subtitle is told with its lines and how long it was shown, once the page that clears it arrives", "[session][teletext][subscription]")
{
    Table table;
    const auto sink = std::make_shared<Collector>();
    const auto subscription = table.follow(qvntuner::TeletextSubtitleCues{qvntuner::TeletextAddress::from_parts(8, 0x88).value()}, sink);
    table.streams.state_of(channel)->push(joined(testing::subtitle_stream(testing::teletext_pid), next_header(testing::teletext_pid, 8, 0x90, 2)));
    REQUIRE(testing::eventually([&] { return !bodies_of<qvntuner::TeletextCueShown>(sink->events()).empty(); }));

    const auto heard = sink->events();
    const auto cues = bodies_of<qvntuner::TeletextCueShown>(heard);
    REQUIRE(cues.size() == 1);
    CHECK(cues[0]->lines == std::vector<std::string>{"Hi"});
    CHECK(cues[0]->start_ticks == 90'000);
    CHECK(cues[0]->duration_ticks == 180'000);
    CHECK(bodies_of<qvntuner::TeletextPageStored>(heard).empty());
    subscription->cancel();
}

TEST_CASE("A session that is closed tells each subscription it was stopped, once and last", "[session][teletext][subscription]")
{
    Table table;
    const auto sink = std::make_shared<Collector>();
    sink->hold();
    const auto subscription = table.follow(qvntuner::TeletextPageChanges{}, sink);
    auto watching = table.sessions.acquire(channel);
    REQUIRE(watching);
    table.streams.state_of(channel)->push(testing::service_stream(testing::teletext_pid));
    // One event waits in the sink, the rest queue.
    REQUIRE(testing::eventually([&] { return sink->entered() >= 1; }, 10s));

    std::jthread closer([&] { subscription->close(); });
    sink->release();
    closer.join();

    const auto events = sink->events();
    REQUIRE_FALSE(bodies_of<qvntuner::TeletextPageStored>(events).empty());
    const auto ended = bodies_of<qvntuner::TeletextEnded>(events);
    REQUIRE(ended.size() == 1);
    CHECK(ended[0]->reason == qvntuner::TeletextEndReason::stopped);
    CHECK(std::holds_alternative<qvntuner::TeletextEnded>(events.back().body));
    CHECK_FALSE(subscription->active());
}

TEST_CASE("A channel whose source ends ends the subscription with the loss of the channel", "[session][teletext][subscription]")
{
    Table table;
    const auto sink = std::make_shared<Collector>();
    const auto subscription = table.follow(qvntuner::TeletextPageChanges{}, sink);
    table.streams.state_of(channel)->end(application::StreamEnd::source_ended);
    REQUIRE(testing::eventually([&] { return !bodies_of<qvntuner::TeletextEnded>(sink->events()).empty(); }));

    const auto heard = sink->events();
    const auto ended = bodies_of<qvntuner::TeletextEnded>(heard);
    REQUIRE(ended.size() == 1);
    CHECK(ended[0]->reason == qvntuner::TeletextEndReason::source_ended);
}

TEST_CASE("A sink that falls behind loses the oldest events, is told how many, and the numbers show the gap", "[session][teletext][subscription]")
{
    Table table;
    const auto sink = std::make_shared<Collector>();
    const auto written = std::make_shared<testing::RecordingDiagnostics>();
    sink->hold();
    const auto subscription = table.follow(qvntuner::TeletextPageChanges{}, sink, written);
    auto watching = table.sessions.acquire(channel);
    REQUIRE(watching);
    constexpr unsigned pages = session::TeletextSubscription::queue_capacity + 6;
    table.streams.state_of(channel)->push(many_pages(testing::teletext_pid, 2));
    REQUIRE(testing::eventually([&] { return sink->entered() >= 1; }, 10s));
    table.streams.state_of(channel)->push(many_pages(testing::teletext_pid, pages - 2, 2));
    // The sink holds one event; the queue overflows.
    REQUIRE(testing::eventually([&] { return (*watching)->cache().sequence() >= pages - 1; }, 10s));
    REQUIRE(testing::eventually([&] { return written->count(application::DiagnosticLevel::warning, "events.lagged") != 0; }, 10s));
    sink->release();
    REQUIRE(testing::eventually([&] { return !bodies_of<qvntuner::TeletextMissed>(sink->events()).empty(); }, 10s));

    const auto events = sink->events();
    const auto missed = bodies_of<qvntuner::TeletextMissed>(events);
    CHECK(missed[0]->missed >= pages - session::TeletextSubscription::queue_capacity - 1);
    // The numbers jump by the events that were replaced.
    const auto replacing = std::ranges::find_if(events, [](const TeletextEvent& event) { return std::holds_alternative<qvntuner::TeletextMissed>(event.body); });
    REQUIRE(replacing != events.begin());
    CHECK(replacing->sequence - std::prev(replacing)->sequence - 1 == missed[0]->missed);
    CHECK(written->last_message("events.lagged").contains("A subscription fell behind"));
    CHECK(written->count(application::DiagnosticLevel::error) == 0);
    for (std::size_t at = 1; at < events.size(); ++at) {
        CHECK(events[at].sequence > events[at - 1].sequence);
    }
    subscription->cancel();
}

TEST_CASE("A sink that cancels its own subscription is not called again and nothing waits for it", "[session][teletext][subscription]")
{
    Table table;
    const auto sink = std::make_shared<Collector>();
    std::shared_ptr<session::TeletextSubscription> subscription;
    sink->action = [&](const TeletextEvent&) { subscription->cancel(); };
    subscription = table.follow(qvntuner::TeletextPageChanges{}, sink);
    // Several events queue behind the one that cancels.
    table.streams.state_of(channel)->push(many_pages(testing::teletext_pid, 6));
    REQUIRE(testing::eventually([&] { return sink->count() >= 1; }));
    REQUIRE(testing::eventually([&] { return !subscription->active(); }));

    // Destruction joins the reader: the count is final.
    subscription.reset();
    CHECK(sink->count() == 1);
    CHECK(bodies_of<qvntuner::TeletextEnded>(sink->events()).empty());
}

TEST_CASE("A thread the system refuses leaves no subscription and gives the use of the channel back", "[session][teletext][subscription]")
{
    Table table;
    const auto sink = std::make_shared<Collector>();
    const application::ThreadLauncher refusing = [](std::function<void()>) -> std::thread { throw std::system_error(std::make_error_code(std::errc::resource_unavailable_try_again)); };
    auto lease = table.sessions.acquire(channel);
    REQUIRE(lease);
    const auto refused = session::TeletextSubscription::start(std::move(*lease), qvntuner::TeletextPageChanges{}, sink, table.steady,
        std::make_shared<application::SilentDiagnostics>(), refusing);
    REQUIRE_FALSE(refused);
    CHECK(refused.error() == application::SubscribeRefusal::unavailable);

    const auto next = table.follow(qvntuner::TeletextPageChanges{}, sink);
    CHECK(next->active());
    next->cancel();
}

TEST_CASE("A subscription writes its start, its end and its cancellation at the levels of a lifecycle, and never a fault or a channel", "[session][teletext][subscription][logging]")
{
    Table table;
    const auto diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();
    diagnostics->take_from(application::DiagnosticLevel::trace);
    const auto sink = std::make_shared<Collector>();
    auto lease = table.sessions.acquire(channel);
    REQUIRE(lease);
    const auto started = session::TeletextSubscription::start(std::move(*lease), qvntuner::TeletextPageChanges{}, sink, table.steady, diagnostics);
    REQUIRE(started);
    using application::DiagnosticLevel;
    CHECK(diagnostics->count(DiagnosticLevel::debug, "teletext.subscription_started") == 1);

    table.streams.state_of(channel)->end(application::StreamEnd::source_ended);
    REQUIRE(testing::eventually([&] { return !bodies_of<qvntuner::TeletextEnded>(sink->events()).empty(); }));
    CHECK(diagnostics->count(DiagnosticLevel::debug, "teletext.subscription_ended") == 1);
    CHECK(diagnostics->last_message("teletext.subscription_ended").find("source ended") != std::string::npos);
    (*started)->cancel();
    CHECK(diagnostics->count(DiagnosticLevel::trace, "teletext.subscription_cancelled") == 1);
    CHECK(diagnostics->count(DiagnosticLevel::warning) == 0);
    CHECK(diagnostics->count(DiagnosticLevel::error) == 0);
    for (const auto& line : diagnostics->lines()) { CHECK(line.message.find("channel") == std::string::npos); }
}

TEST_CASE("A session that ends its subscriptions writes one debug line for each and no warning", "[session][teletext][subscription][logging]")
{
    Table table;
    const auto diagnostics = std::make_shared<qvn::testing::RecordingDiagnostics>();
    const auto sink = std::make_shared<Collector>();
    auto lease = table.sessions.acquire(channel);
    REQUIRE(lease);
    const auto started = session::TeletextSubscription::start(std::move(*lease), qvntuner::TeletextPageChanges{}, sink, table.steady, diagnostics);
    REQUIRE(started);

    (*started)->close();

    CHECK(diagnostics->count(application::DiagnosticLevel::debug, "teletext.subscription_closed") == 1);
    CHECK(diagnostics->count(application::DiagnosticLevel::warning) == 0);
}

TEST_CASE("The registry of teletext subscriptions reserves its places one at a time, gives back what is not used and refuses past the limit", "[teletext][registry]")
{
    qvn::session::TeletextSubscriptions registry;
    std::vector<std::optional<qvn::session::TeletextSubscriptions::Reservation>> places;
    for (std::size_t each = 0; each < qvn::session::TeletextSubscriptions::most; ++each) {
        auto place = registry.reserve();
        REQUIRE(place.has_value());
        places.push_back(std::move(place));
    }
    CHECK_FALSE(registry.reserve().has_value());
    places.pop_back();
    auto again = registry.reserve();
    REQUIRE(again.has_value());
    CHECK_FALSE(registry.reserve().has_value());
    registry.close();
    CHECK_FALSE(registry.reserve().has_value());
}

TEST_CASE("Two threads that reserve the last place at once leave one with it and the other refused", "[teletext][registry][race]")
{
    for (int round = 0; round < 200; ++round) {
        qvn::session::TeletextSubscriptions registry;
        std::vector<std::optional<qvn::session::TeletextSubscriptions::Reservation>> taken;
        for (std::size_t each = 0; each + 1 < qvn::session::TeletextSubscriptions::most; ++each) { taken.push_back(registry.reserve()); }
        std::atomic<int> won{0};
        std::latch go(3);
        std::optional<qvn::session::TeletextSubscriptions::Reservation> first;
        std::optional<qvn::session::TeletextSubscriptions::Reservation> second;
        {
            std::jthread one([&] {
                go.arrive_and_wait();
                if (auto place = registry.reserve()) { first.emplace(std::move(*place)); ++won; }
            });
            std::jthread two([&] {
                go.arrive_and_wait();
                if (auto place = registry.reserve()) { second.emplace(std::move(*place)); ++won; }
            });
            go.arrive_and_wait();
        }
        CHECK(won.load() == 1);
    }
}

TEST_CASE("A subscription ends with the reason of the session of its channel: a stream cut off for being slow, a read that throws, a stream gone silent", "[session][teletext][subscription]")
{
    using Reason = qvntuner::TeletextEndReason;
    /// @brief How a channel stops being served.
    enum class Cause { slow, throwing, silent };
    /// @brief A cause and the reason a subscription ends with.
    struct Case {
        /// @brief The cause.
        Cause cause;
        /// @brief The reason expected.
        Reason expected;
    };
    for (const Case each : {Case{Cause::slow, Reason::too_slow}, Case{Cause::throwing, Reason::failed}, Case{Cause::silent, Reason::silent}}) {
        INFO("cause " << static_cast<int>(each.cause));
        testing::ManualSteadyClock manual;
        Table table(each.cause == Cause::silent ? testing::limits(1000ms, 100ms) : testing::limits(), &manual);
        const auto sink = std::make_shared<Collector>();
        const auto subscription = table.follow(qvntuner::TeletextPageChanges{}, sink);
        if (each.cause == Cause::slow) { table.streams.state_of(channel)->end(testing::StreamEnd::too_slow); }
        if (each.cause == Cause::throwing) { table.streams.state_of(channel)->fail_read = true; }
        if (each.cause == Cause::silent) { manual.advance(200ms); }

        REQUIRE(testing::eventually([&] { return !bodies_of<qvntuner::TeletextEnded>(sink->events()).empty(); }, 10s));
        const auto events = sink->events();
        const auto ended = bodies_of<qvntuner::TeletextEnded>(events);
        REQUIRE(ended.size() == 1);
        CHECK(ended[0]->reason == each.expected);
        CHECK_FALSE(subscription->active());
    }
}

TEST_CASE("A page stored again replaces the one stored before it only for the same address and sub-code, and no other event replaces or is replaced", "[session][teletext][policy]")
{
    using Policy = session::TeletextEventPolicy;
    const auto page = qvntuner::TeletextAddress::from_parts(1, 0x10).value();
    const auto other = qvntuner::TeletextAddress::from_parts(1, 0x11).value();
    const auto stored = [](qvntuner::TeletextAddress address, std::uint16_t subcode, std::uint64_t change) {
        return TeletextEvent{0, qvntuner::TeletextPageStored{address, subcode, change}};
    };

    CHECK(Policy::replaces(stored(page, 0, 1), stored(page, 0, 2)));
    CHECK_FALSE(Policy::replaces(stored(page, 0, 1), stored(page, 1, 2)));
    CHECK_FALSE(Policy::replaces(stored(page, 0, 1), stored(other, 0, 2)));

    const TeletextEvent cue{0, qvntuner::TeletextCueShown{0, 1, {"a"}}};
    const TeletextEvent lost = Policy::missed(3, 9);
    const TeletextEvent end = Policy::ended(10);
    for (const TeletextEvent* kept : {&cue, &lost, &end}) {
        CHECK_FALSE(Policy::replaces(*kept, stored(page, 0, 3)));
        CHECK_FALSE(Policy::replaces(stored(page, 0, 3), *kept));
        CHECK_FALSE(Policy::replaces(*kept, *kept));
    }
    CHECK(lost.sequence == 9);
    CHECK(Policy::missed_count(lost) == 3);
    CHECK_FALSE(Policy::missed_count(cue).has_value());
    CHECK_FALSE(Policy::missed_count(stored(page, 0, 1)).has_value());
    CHECK(end.sequence == 10);
    CHECK(std::get<qvntuner::TeletextEnded>(end.body).reason == qvntuner::TeletextEndReason::stopped);
}