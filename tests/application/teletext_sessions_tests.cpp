#include <atomic>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <vector>

#include "application/teletext/teletext_sessions.hpp"
#include "teletext_service_stream.hpp"

using namespace qvn;
using namespace qvn::application;
using namespace qvn::application::teletext;
using namespace std::chrono_literals;

namespace {

using Bytes = std::vector<std::uint8_t>;

constexpr std::uint16_t pid = 0x0150;

/// @brief Holds what a scripted stream will give, shared between the stream and the test.
struct StreamState {
    struct Item {
        bool ends;
        Bytes bytes;
        StreamEnd reason;
    };

    void push(Bytes bytes)
    {
        {
            const std::scoped_lock lock(mutex);
            script.push_back({false, std::move(bytes), StreamEnd::idle});
        }
        changed.notify_all();
    }

    void end(StreamEnd reason)
    {
        {
            const std::scoped_lock lock(mutex);
            script.push_back({true, {}, reason});
        }
        changed.notify_all();
    }

    std::mutex mutex;
    std::condition_variable changed;
    std::deque<Item> script;
    std::atomic<bool> alive{true};
};

class ScriptedStream final : public ChannelStream {
public:
    explicit ScriptedStream(std::shared_ptr<StreamState> state) : state_(std::move(state)) {}
    ~ScriptedStream() override { state_->alive = false; }

    std::expected<std::vector<std::uint8_t>, StreamEnd> read(std::chrono::milliseconds wait) override
    {
        std::unique_lock lock(state_->mutex);
        state_->changed.wait_for(lock, wait, [this] { return !state_->script.empty(); });
        if (state_->script.empty()) { return std::unexpected(StreamEnd::idle); }
        auto item = std::move(state_->script.front());
        state_->script.pop_front();
        if (item.ends) { return std::unexpected(item.reason); }
        return std::move(item.bytes);
    }

private:
    std::shared_ptr<StreamState> state_;
};

class ScriptedStreams final : public ChannelStreams {
public:
    std::expected<std::unique_ptr<ChannelStream>, ChannelOpenError> open(std::uint32_t number) override
    {
        ++opens;
        const std::scoped_lock lock(mutex);
        if (refusal.has_value()) { return std::unexpected(*refusal); }
        auto state = std::make_shared<StreamState>();
        states[number] = state;
        return std::make_unique<ScriptedStream>(state);
    }

    std::shared_ptr<StreamState> state_of(std::uint32_t number)
    {
        const std::scoped_lock lock(mutex);
        return states.at(number);
    }

    std::atomic<int> opens{0};
    std::optional<ChannelOpenError> refusal;
    std::mutex mutex;
    std::map<std::uint32_t, std::shared_ptr<StreamState>> states;
};

class FixedPids final : public TeletextPidSource {
public:
    std::optional<std::uint16_t> pid_of(std::uint32_t channel) const override
    {
        const auto found = pids.find(channel);
        if (found == pids.end()) { return std::nullopt; }
        return found->second;
    }

    std::map<std::uint32_t, std::uint16_t> pids{{7, pid}, {8, pid}, {9, pid}};
};

/// @brief Tells a time the test moves by hand.
class HandClock {
public:
    TeletextSession::Clock::time_point now() const { return TeletextSession::Clock::time_point(std::chrono::milliseconds(milliseconds.load())); }
    void advance(std::chrono::milliseconds by) { milliseconds += by.count(); }

    std::atomic<std::int64_t> milliseconds{1'000'000};
};

class Reports {
public:
    void add(const TeletextSessionReport& report)
    {
        {
            const std::scoped_lock lock(mutex);
            if (throws) { throw std::runtime_error("fixture reporter failure"); }
            reports.push_back(report);
        }
        changed.notify_all();
    }

    bool wait_for_count(std::size_t count)
    {
        std::unique_lock lock(mutex);
        return changed.wait_for(lock, 5s, [&] { return reports.size() >= count; });
    }

    std::mutex mutex;
    std::condition_variable changed;
    std::vector<TeletextSessionReport> reports;
    bool throws = false;
};

template <typename Predicate>
bool eventually(Predicate predicate)
{
    const auto deadline = std::chrono::steady_clock::now() + 5s;
    while (!predicate()) {
        if (std::chrono::steady_clock::now() > deadline) { return false; }
        std::this_thread::sleep_for(1ms);
    }
    return true;
}

TeletextSessionLimits limits(std::chrono::milliseconds idle = 1000ms, std::chrono::milliseconds silence = 3'600'000ms)
{
    TeletextSessionLimits made;
    made.max_sessions = 2;
    made.idle_time = idle;
    made.read_wait = 2ms;
    made.silence_patience = silence;
    return made;
}

/// @brief Holds a table of sessions with its fakes.
struct Rig {
    explicit Rig(TeletextSessionLimits chosen = limits())
        : sessions(streams, pids, [this] { return clock.now(); }, chosen, [this](const TeletextSessionReport& report) { reports.add(report); })
    {
    }

    ScriptedStreams streams;
    FixedPids pids;
    HandClock clock;
    Reports reports;
    TeletextSessions sessions;
};

} // namespace

TEST_CASE("A session decodes the teletext of the channel it opened and the pages reach its cache", "[teletext][sessions]")
{
    Rig rig;
    auto lease = rig.sessions.acquire(7);
    REQUIRE(lease.has_value());

    rig.streams.state_of(7)->push(testing::service_stream(pid));
    REQUIRE(lease.value()->cache().wait_for_change(0, 5s));
    rig.streams.state_of(7)->end(StreamEnd::source_ended);
    REQUIRE(lease.value()->wait_until_finished(5s));

    const auto first = lease.value()->cache().latest(1, 0x10);
    const auto second = lease.value()->cache().latest(1, 0x11);
    REQUIRE(first.has_value());
    REQUIRE(second.has_value());
    CHECK(first->at(1, 0).character == U'o');
    CHECK(second->at(1, 0).character == U'n');
    CHECK(lease.value()->stats().assembly.pages == 2);
}

TEST_CASE("Two requests for one channel share one session and one opening", "[teletext][sessions]")
{
    Rig rig;

    auto first = rig.sessions.acquire(7);
    auto second = rig.sessions.acquire(7);

    REQUIRE(first.has_value());
    REQUIRE(second.has_value());
    CHECK(&**first == &**second);
    CHECK(rig.streams.opens == 1);
    CHECK(rig.sessions.size() == 1);
}

TEST_CASE("A channel with no known teletext PID is refused without opening it", "[teletext][sessions]")
{
    Rig rig;

    const auto lease = rig.sessions.acquire(99);

    REQUIRE_FALSE(lease.has_value());
    CHECK(lease.error() == TeletextOpenError::absent);
    CHECK(rig.streams.opens == 0);
    CHECK(rig.sessions.size() == 0);
}

TEST_CASE("The refusals of the channel become the refusals of the session", "[teletext][sessions]")
{
    struct Case {
        ChannelOpenError given;
        TeletextOpenError expected;
    };
    const auto each = GENERATE(Case{ChannelOpenError::unknown_channel, TeletextOpenError::unknown_channel},
        Case{ChannelOpenError::tuner_busy, TeletextOpenError::tuner_busy}, Case{ChannelOpenError::no_signal, TeletextOpenError::no_signal},
        Case{ChannelOpenError::failed, TeletextOpenError::failed}, Case{ChannelOpenError::lease_unknown, TeletextOpenError::failed},
        Case{ChannelOpenError::lease_channel_mismatch, TeletextOpenError::failed}, Case{ChannelOpenError::recording_disabled, TeletextOpenError::failed},
        Case{ChannelOpenError::plp_required, TeletextOpenError::plp_required}, Case{ChannelOpenError::plp_unsupported, TeletextOpenError::plp_unsupported},
        Case{ChannelOpenError::cancelled, TeletextOpenError::cancelled});
    Rig rig;
    rig.streams.refusal = each.given;

    const auto lease = rig.sessions.acquire(7);

    REQUIRE_FALSE(lease.has_value());
    CHECK(lease.error() == each.expected);
    CHECK(rig.sessions.size() == 0);
}

TEST_CASE("The refusals of a session have the codes the channel routes use", "[teletext][sessions]")
{
    CHECK(code_of(TeletextOpenError::absent) == "teletext.absent");
    CHECK(code_of(TeletextOpenError::session_limit) == "teletext.session_limit");
    CHECK(code_of(TeletextOpenError::unknown_channel) == code_of(ChannelOpenError::unknown_channel));
    CHECK(code_of(TeletextOpenError::tuner_busy) == code_of(ChannelOpenError::tuner_busy));
    CHECK(code_of(TeletextOpenError::no_signal) == code_of(ChannelOpenError::no_signal));
    CHECK(code_of(TeletextOpenError::plp_required) == code_of(ChannelOpenError::plp_required));
    CHECK(code_of(TeletextOpenError::plp_unsupported) == code_of(ChannelOpenError::plp_unsupported));
    CHECK(code_of(TeletextOpenError::cancelled) == code_of(ChannelOpenError::cancelled));
    CHECK(code_of(TeletextOpenError::failed) == code_of(ChannelOpenError::failed));
}

TEST_CASE("No more sessions open than the limit, and a place frees when a session ends", "[teletext][sessions]")
{
    Rig rig;
    auto first = rig.sessions.acquire(7);
    auto second = rig.sessions.acquire(8);
    REQUIRE(first.has_value());
    REQUIRE(second.has_value());

    const auto third = rig.sessions.acquire(9);

    REQUIRE_FALSE(third.has_value());
    CHECK(third.error() == TeletextOpenError::session_limit);
    CHECK(rig.streams.opens == 2);
    rig.streams.state_of(7)->end(StreamEnd::source_ended);
    REQUIRE(first.value()->wait_until_finished(5s));
    const auto after = rig.sessions.acquire(9);
    CHECK(after.has_value());
    CHECK(rig.sessions.size() == 2);
}

TEST_CASE("A session whose channel is lost ends, closes its cache, releases its stream and reports once", "[teletext][sessions]")
{
    Rig rig;
    auto lease = rig.sessions.acquire(7);
    REQUIRE(lease.has_value());
    const auto state = rig.streams.state_of(7);

    state->push(testing::service_stream(pid));
    state->end(StreamEnd::source_ended);

    REQUIRE(lease.value()->wait_until_finished(5s));
    REQUIRE(rig.reports.wait_for_count(1));
    CHECK(lease.value()->end() == TeletextSessionEnd::source_ended);
    CHECK(lease.value()->cache().closed());
    CHECK(eventually([&] { return !state->alive.load(); }));
    const std::scoped_lock lock(rig.reports.mutex);
    REQUIRE(rig.reports.reports.size() == 1);
    CHECK(rig.reports.reports[0].channel == 7);
    CHECK(rig.reports.reports[0].end == TeletextSessionEnd::source_ended);
    CHECK(rig.reports.reports[0].stats.assembly.pages == 2);
}

TEST_CASE("A stream that ends in the middle of a page still gives the page", "[teletext][sessions]")
{
    Rig rig;
    auto lease = rig.sessions.acquire(7);
    REQUIRE(lease.has_value());
    const auto all = testing::service_stream(pid);

    rig.streams.state_of(7)->push(Bytes(all.begin(), all.begin() + 188));
    rig.streams.state_of(7)->end(StreamEnd::source_ended);

    REQUIRE(lease.value()->wait_until_finished(5s));
    const auto page = lease.value()->cache().latest(1, 0x10);
    REQUIRE(page.has_value());
    CHECK(page->at(1, 0).character == U'o');
}

TEST_CASE("A session that fell behind the stream ends as too slow", "[teletext][sessions]")
{
    Rig rig;
    auto lease = rig.sessions.acquire(7);
    REQUIRE(lease.has_value());

    rig.streams.state_of(7)->end(StreamEnd::too_slow);

    REQUIRE(lease.value()->wait_until_finished(5s));
    CHECK(lease.value()->end() == TeletextSessionEnd::too_slow);
}

TEST_CASE("A stream silent for longer than the patience ends the session", "[teletext][sessions]")
{
    Rig rig(limits(1000ms, 500ms));
    auto lease = rig.sessions.acquire(7);
    REQUIRE(lease.has_value());
    CHECK_FALSE(lease.value()->wait_until_finished(20ms));

    rig.clock.advance(400ms);
    CHECK_FALSE(lease.value()->wait_until_finished(20ms));
    rig.clock.advance(200ms);

    REQUIRE(lease.value()->wait_until_finished(5s));
    CHECK(lease.value()->end() == TeletextSessionEnd::silent);
}

TEST_CASE("Bytes that keep coming keep a silent-looking stream alive", "[teletext][sessions]")
{
    Rig rig(limits(1000ms, 500ms));
    auto lease = rig.sessions.acquire(7);
    REQUIRE(lease.has_value());

    for (int round = 0; round < 5; ++round) {
        rig.clock.advance(400ms);
        rig.streams.state_of(7)->push(Bytes(10, 0x00));
        CHECK_FALSE(lease.value()->wait_until_finished(15ms));
    }

    CHECK_FALSE(lease.value()->finished());
}

TEST_CASE("A session with a user does not go idle however long it waits", "[teletext][sessions]")
{
    Rig rig;
    auto lease = rig.sessions.acquire(7);
    REQUIRE(lease.has_value());

    rig.clock.advance(5000ms);

    CHECK_FALSE(lease.value()->wait_until_finished(30ms));
}

TEST_CASE("Once its last user is gone a session ends as idle after the idle time", "[teletext][sessions]")
{
    Rig rig;
    {
        auto lease = rig.sessions.acquire(7);
        REQUIRE(lease.has_value());
        CHECK(lease.value()->channel() == 7);
    }
    rig.clock.advance(500ms);
    std::this_thread::sleep_for(30ms);
    {
        const std::scoped_lock early(rig.reports.mutex);
        CHECK(rig.reports.reports.empty());
    }
    rig.clock.advance(1000ms);

    REQUIRE(rig.reports.wait_for_count(1));
    const std::scoped_lock lock(rig.reports.mutex);
    REQUIRE(rig.reports.reports.size() == 1);
    CHECK(rig.reports.reports[0].end == TeletextSessionEnd::idle);
}
TEST_CASE("A session that ended is replaced by a new one at the next request", "[teletext][sessions]")
{
    Rig rig;
    auto first = rig.sessions.acquire(7);
    REQUIRE(first.has_value());
    const TeletextSession* const before = &**first;
    rig.streams.state_of(7)->end(StreamEnd::source_ended);
    REQUIRE(first.value()->wait_until_finished(5s));

    auto second = rig.sessions.acquire(7);

    REQUIRE(second.has_value());
    CHECK(&**second != before);
    CHECK(rig.streams.opens == 2);
    CHECK_FALSE(second.value()->finished());
}

TEST_CASE("Destroying the table stops its sessions and releases their streams", "[teletext][sessions]")
{
    std::shared_ptr<StreamState> state;
    {
        Rig rig;
        auto lease = rig.sessions.acquire(7);
        REQUIRE(lease.has_value());
        state = rig.streams.state_of(7);
        CHECK(state->alive.load());
    }

    CHECK_FALSE(state->alive.load());
}

TEST_CASE("A reporter that throws is counted and the session still ends", "[teletext][sessions]")
{
    Rig rig;
    rig.reports.throws = true;
    auto lease = rig.sessions.acquire(7);
    REQUIRE(lease.has_value());

    rig.streams.state_of(7)->end(StreamEnd::source_ended);

    REQUIRE(lease.value()->wait_until_finished(5s));
    CHECK(eventually([&] { return lease.value()->reporter_failures() == 1; }));
}

TEST_CASE("A table and a session refuse what they cannot work with", "[teletext][sessions]")
{
    ScriptedStreams streams;
    FixedPids pids;
    TeletextSessionLimits none = limits();
    none.max_sessions = 0;

    CHECK_THROWS_AS(TeletextSessions(streams, pids, {}, limits(), {}), std::invalid_argument);
    CHECK_THROWS_AS(TeletextSessions(streams, pids, [] { return TeletextSession::Clock::now(); }, none, {}), std::invalid_argument);
    CHECK_THROWS_AS(TeletextSession(7, pid, nullptr, [] { return TeletextSession::Clock::now(); }, limits(), {}), std::invalid_argument);
    CHECK_THROWS_AS(TeletextSession(7, pid, std::make_unique<ScriptedStream>(std::make_shared<StreamState>()), {}, limits(), {}), std::invalid_argument);
    CHECK_THROWS_AS(TeletextSession(7, 0x2000, std::make_unique<ScriptedStream>(std::make_shared<StreamState>()),
                        [] { return TeletextSession::Clock::now(); }, limits(), {}),
        std::invalid_argument);
}

TEST_CASE("Many threads opening, using and leaving two channels while their streams end do not break the table", "[teletext][sessions]")
{
    Rig rig;
    std::atomic<bool> stop{false};
    std::vector<std::thread> users;
    for (int user = 0; user < 4; ++user) {
        users.emplace_back([&rig, user] {
            for (int round = 0; round < 100; ++round) {
                auto lease = rig.sessions.acquire(static_cast<std::uint32_t>(7 + (user + round) % 2));
                if (lease.has_value()) { static_cast<void>(lease.value()->cache().keys()); }
            }
        });
    }
    std::thread feeder([&] {
        while (!stop.load()) {
            for (const std::uint32_t channel : {7U, 8U}) {
                std::shared_ptr<StreamState> state;
                {
                    const std::scoped_lock lock(rig.streams.mutex);
                    if (const auto found = rig.streams.states.find(channel); found != rig.streams.states.end()) { state = found->second; }
                }
                if (state) { state->end(StreamEnd::source_ended); }
            }
            std::this_thread::sleep_for(1ms);
        }
    });

    for (auto& user : users) { user.join(); }
    stop = true;
    feeder.join();

    CHECK(rig.streams.opens >= 2);
    CHECK(rig.sessions.size() <= 2);
}