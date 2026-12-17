#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <future>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "../support/counting_clock.hpp"
#include "../support/manual_steady_clock.hpp"
#include "../support/precondition_trap.hpp"
#include "../support/present.hpp"
#include "../support/recording_diagnostics.hpp"
#include "application/teletext/teletext_sessions.hpp"
#include "teletext_service_stream.hpp"
#include "teletext_session_fakes.hpp"

using namespace qvn;
using namespace qvn::application;
using namespace qvn::application::teletext;
using namespace std::chrono_literals;

namespace {

using testing::Bytes;
using testing::CountingClock;
using testing::FixedPids;
using testing::ManualSteadyClock;
using testing::Reports;
using testing::ScriptedStream;
using testing::ScriptedStreams;
using testing::StreamState;
using testing::ended_as;
using testing::eventually;
using testing::limits;

/// @brief The packet identifier the fixture channels carry teletext on.
constexpr std::uint16_t pid = testing::teletext_pid;

/// @brief Holds a table of sessions with its fakes.
struct Rig {
    /// @brief Makes a rig.
    /// @param chosen The limits of the sessions.
    explicit Rig(TeletextSessionLimits chosen = limits())
        : sessions(streams, pids, clock, chosen, reports, diagnostics)
    {
    }

    /// @brief Opens the streams of the sessions.
    ScriptedStreams streams;
    /// @brief Tells the PID of each channel.
    FixedPids pids;
    /// @brief The clock the sessions read.
    CountingClock clock;
    /// @brief Takes the reports of the sessions that end.
    Reports reports;
    /// @brief Takes the lines of the sessions.
    testing::RecordingDiagnostics diagnostics;
    /// @brief The table under test.
    TeletextSessions sessions;
};

/// @brief Waits until a session has made one whole look at its stream after this call.
/// @param state The state of the stream.
/// @return `true` if the look was made in time; otherwise `false`.
bool looked(const StreamState& state)
{
    const auto seen = state.reads.load();
    return eventually([&] { return state.reads.load() >= seen + 2; });
}

/// @brief Waits until a request is waiting for an opening, which is when it keeps reading the clock.
/// @param clock The clock the request reads.
/// @param seen The number of reads made before the request started.
/// @return `true` if the request is waiting; otherwise `false`.
bool waits_for_opening(const CountingClock& clock, unsigned seen)
{
    return eventually([&] { return clock.reads() >= seen + 2; });
}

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
    CHECK(testing::present(first).at(1, 0).character == U'o');
    CHECK(testing::present(second).at(1, 0).character == U'n');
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

TEST_CASE("A channel with no teletext PID is refused as absent and one the line-up lacks as unknown, without opening either", "[teletext][sessions]")
{
    Rig rig;

    const auto without = rig.sessions.acquire(20);
    const auto unlisted = rig.sessions.acquire(99);

    REQUIRE_FALSE(without.has_value());
    CHECK(without.error() == TeletextOpenError::absent);
    REQUIRE_FALSE(unlisted.has_value());
    CHECK(unlisted.error() == TeletextOpenError::unknown_channel);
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
        Case{ChannelOpenError::cancelled, TeletextOpenError::cancelled}, Case{ChannelOpenError::tuner_gone, TeletextOpenError::failed});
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
    CHECK(code_of(TeletextOpenError::opening) == "teletext.opening");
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
    CHECK(ended_as(*lease.value(), TeletextSessionEnd::source_ended));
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
    CHECK(testing::present(page).at(1, 0).character == U'o');
}

TEST_CASE("A session that fell behind the stream ends as too slow", "[teletext][sessions]")
{
    Rig rig;
    auto lease = rig.sessions.acquire(7);
    REQUIRE(lease.has_value());

    rig.streams.state_of(7)->end(StreamEnd::too_slow);

    REQUIRE(lease.value()->wait_until_finished(5s));
    CHECK(ended_as(*lease.value(), TeletextSessionEnd::too_slow));
}

TEST_CASE("A stream silent for longer than the patience ends the session", "[teletext][sessions]")
{
    Rig rig(limits(1000ms, 500ms));
    auto lease = rig.sessions.acquire(7);
    REQUIRE(lease.has_value());
    const auto state = rig.streams.state_of(7);
    REQUIRE(looked(*state));
    CHECK_FALSE(lease.value()->finished());

    rig.clock.advance(400ms);
    REQUIRE(looked(*state));
    CHECK_FALSE(lease.value()->finished());
    rig.clock.advance(200ms);

    REQUIRE(lease.value()->wait_until_finished(5s));
    CHECK(ended_as(*lease.value(), TeletextSessionEnd::silent));
}

TEST_CASE("Bytes that keep coming keep a silent-looking stream alive", "[teletext][sessions]")
{
    Rig rig(limits(1000ms, 500ms));
    auto lease = rig.sessions.acquire(7);
    REQUIRE(lease.has_value());

    for (int round = 0; round < 5; ++round) {
        rig.clock.advance(400ms);
        rig.streams.state_of(7)->push(Bytes(10, 0x00));
        REQUIRE(looked(*rig.streams.state_of(7)));
        CHECK_FALSE(lease.value()->finished());
    }

    CHECK_FALSE(lease.value()->finished());
}

TEST_CASE("A session with a user does not go idle however long it waits", "[teletext][sessions]")
{
    Rig rig;
    auto lease = rig.sessions.acquire(7);
    REQUIRE(lease.has_value());

    rig.clock.advance(5000ms);

    REQUIRE(looked(*rig.streams.state_of(7)));
    CHECK_FALSE(lease.value()->finished());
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
    REQUIRE(looked(*rig.streams.state_of(7)));
    CHECK(rig.reports.count() == 0);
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

TEST_CASE("An observer that throws is counted and the session still ends", "[teletext][sessions]")
{
    Rig rig;
    rig.reports.throws = true;
    auto lease = rig.sessions.acquire(7);
    REQUIRE(lease.has_value());

    rig.streams.state_of(7)->end(StreamEnd::source_ended);

    REQUIRE(lease.value()->wait_until_finished(5s));
    CHECK(eventually([&] { return lease.value()->observer_failures() == 1; }));
}

TEST_CASE("A table and a session refuse what they cannot work with", "[teletext][sessions]")
{
    ScriptedStreams streams;
    FixedPids pids;
    TeletextSessionLimits none = limits();
    none.max_sessions = 0;

    SilentSessionObserver silent;
    testing::RecordingDiagnostics diagnostics;
    const SystemSteadyClock clock;
    const qvn::testing::PreconditionTrap trap;
    CHECK_THROWS_AS(TeletextSessions(streams, pids, clock, none, silent, diagnostics), qvn::testing::PreconditionViolation);
    CHECK_THROWS_AS(TeletextSession(7, pid, nullptr, clock, limits(), silent, diagnostics), qvn::testing::PreconditionViolation);
    CHECK_THROWS_AS(TeletextSession(7, 0x2000, std::make_unique<ScriptedStream>(std::make_shared<StreamState>()), clock, limits(), silent, diagnostics),
        qvn::testing::PreconditionViolation);
}

TEST_CASE("Many threads opening, using and leaving two channels while their streams end do not break the table", "[teletext][sessions]")
{
    Rig rig;
    std::atomic<bool> stop{false};
    std::vector<std::thread> users;
    users.reserve(4);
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
            std::this_thread::yield();
        }
    });

    for (auto& user : users) { user.join(); }
    stop = true;
    feeder.join();

    CHECK(rig.streams.opens >= 2);
    CHECK(rig.sessions.size() <= 2);
}

TEST_CASE("A channel that opens slowly does not hold back a channel already open", "[teletext][sessions]")
{
    Rig rig;
    REQUIRE(rig.sessions.acquire(8).has_value());
    rig.streams.hold(7);
    auto slow = std::async(std::launch::async, [&] { return rig.sessions.acquire(7).has_value(); });
    REQUIRE(eventually([&] { return rig.streams.entered == 2; }));

    auto fast = std::async(std::launch::async, [&] { return rig.sessions.acquire(8).has_value(); });
    const bool served_meanwhile = fast.wait_for(5s) == std::future_status::ready;
    rig.streams.release(7);

    CHECK(served_meanwhile);
    CHECK(fast.get());
    CHECK(slow.get());
}

TEST_CASE("Two requests for a channel being opened get its one session and one opening", "[teletext][sessions]")
{
    Rig rig;
    rig.streams.hold(7);
    auto first = std::async(std::launch::async, [&] { return rig.sessions.acquire(7); });
    REQUIRE(eventually([&] { return rig.streams.entered == 1; }));
    const auto seen = rig.clock.reads();
    auto second = std::async(std::launch::async, [&] { return rig.sessions.acquire(7); });
    // The second request must wait behind the opening, not finish.
    REQUIRE(waits_for_opening(rig.clock, seen));
    CHECK(second.wait_for(0ms) == std::future_status::timeout);

    rig.streams.release(7);
    auto one = first.get();
    auto other = second.get();

    REQUIRE(one.has_value());
    REQUIRE(other.has_value());
    CHECK(&**one == &**other);
    CHECK(rig.streams.opens == 1);
    CHECK(rig.sessions.size() == 1);
}

TEST_CASE("A channel being opened counts against the limit", "[teletext][sessions]")
{
    Rig rig;
    rig.streams.hold(7);
    auto slow = std::async(std::launch::async, [&] { return rig.sessions.acquire(7); });
    REQUIRE(eventually([&] { return rig.streams.entered == 1; }));
    const auto second = rig.sessions.acquire(8);

    const auto third = rig.sessions.acquire(9);
    rig.streams.release(7);

    REQUIRE(second.has_value());
    REQUIRE_FALSE(third.has_value());
    CHECK(third.error() == TeletextOpenError::session_limit);
    CHECK(slow.get().has_value());
}

TEST_CASE("A refused opening is the answer of every request that waited for it", "[teletext][sessions]")
{
    Rig rig;
    rig.streams.refusal = ChannelOpenError::tuner_busy;
    rig.streams.hold(7);
    auto first = std::async(std::launch::async, [&] { return rig.sessions.acquire(7); });
    REQUIRE(eventually([&] { return rig.streams.entered == 1; }));
    const auto seen = rig.clock.reads();
    auto second = std::async(std::launch::async, [&] { return rig.sessions.acquire(7); });
    // The second request must wait behind the opening, not finish.
    REQUIRE(waits_for_opening(rig.clock, seen));
    CHECK(second.wait_for(0ms) == std::future_status::timeout);

    rig.streams.release(7);
    const auto one = first.get();
    const auto other = second.get();

    REQUIRE_FALSE(one.has_value());
    REQUIRE_FALSE(other.has_value());
    CHECK(one.error() == TeletextOpenError::tuner_busy);
    CHECK(other.error() == TeletextOpenError::tuner_busy);
    CHECK(rig.sessions.size() == 0);
}

TEST_CASE("An opening that throws leaves the channel free to be opened again", "[teletext][sessions]")
{
    Rig rig;
    rig.streams.fail_next = true;

    CHECK_THROWS_AS(static_cast<void>(rig.sessions.acquire(7)), std::runtime_error);
    const auto again = rig.sessions.acquire(7);

    CHECK(again.has_value());
    CHECK(rig.sessions.size() == 1);
}

TEST_CASE("A session that retires as idle is never handed to a request that races it", "[teletext][sessions]")
{
    Rig rig(limits(100ms));
    std::atomic<bool> retired_under_a_lease{false};
    std::vector<std::thread> users;
    users.reserve(3);
    for (int user = 0; user < 3; ++user) {
        users.emplace_back([&] {
            for (int round = 0; round < 150; ++round) {
                {
                    const auto lease = rig.sessions.acquire(7);
                    if (lease.has_value()) {
                        std::this_thread::yield();
                        if (ended_as(*lease.value(), TeletextSessionEnd::idle)) { retired_under_a_lease = true; }
                    }
                }
                rig.clock.advance(150ms);
            }
        });
    }

    for (auto& user : users) { user.join(); }

    CHECK_FALSE(retired_under_a_lease.load());
}

TEST_CASE("A request that waits for an opening longer than the open wait is refused as opening", "[teletext][sessions]")
{
    auto chosen = limits();
    chosen.open_wait = 100ms;
    Rig rig(chosen);
    rig.streams.hold(7);
    auto first = std::async(std::launch::async, [&] { return rig.sessions.acquire(7); });
    REQUIRE(eventually([&] { return rig.streams.entered == 1; }));

    auto second = std::async(std::launch::async, [&] { return rig.sessions.acquire(7); });
    const bool refused = eventually([&] {
        rig.clock.advance(100ms);
        return second.wait_for(0ms) == std::future_status::ready;
    });
    rig.streams.release(7);

    REQUIRE(refused);
    const auto answer = second.get();
    REQUIRE_FALSE(answer.has_value());
    CHECK(answer.error() == TeletextOpenError::opening);
    CHECK(first.get().has_value());
}

TEST_CASE("A request that waits for an opening that ends in time shares its session", "[teletext][sessions]")
{
    auto chosen = limits();
    chosen.open_wait = 5s;
    Rig rig(chosen);
    rig.streams.hold(7);
    auto first = std::async(std::launch::async, [&] { return rig.sessions.acquire(7); });
    REQUIRE(eventually([&] { return rig.streams.entered == 1; }));
    const auto seen = rig.clock.reads();
    auto second = std::async(std::launch::async, [&] { return rig.sessions.acquire(7); });
    // The second request must wait behind the opening, not finish.
    REQUIRE(waits_for_opening(rig.clock, seen));
    CHECK(second.wait_for(0ms) == std::future_status::timeout);

    rig.streams.release(7);

    CHECK(first.get().has_value());
    CHECK(second.get().has_value());
    CHECK(rig.streams.opens == 1);
}

TEST_CASE("A channel is told to carry teletext, to lack it or to be unknown without opening it", "[teletext][sessions]")
{
    Rig rig;

    CHECK(rig.sessions.availability(7).has_value());
    CHECK(rig.sessions.availability(20).error() == TeletextOpenError::absent);
    CHECK(rig.sessions.availability(99).error() == TeletextOpenError::unknown_channel);
    CHECK(rig.streams.opens == 0);
}

namespace {

/// @brief Makes one entry of a programme map.
/// @param kind The class of the component.
/// @param at The packet identifier.
/// @return The entry.
application::ListedComponent listed(application::ComponentClass kind, std::uint16_t at)
{
    application::ListedComponent entry;
    entry.pid = at;
    entry.kind = kind;
    return entry;
}

} // namespace

TEST_CASE("A channel the line-up holds with no components takes the PID of its teletext from its programme map", "[teletext][sessions]")
{
    Rig rig;
    rig.pids.undescribed = {30};
    // Other classes come first; only the lowest teletext PID wins.
    rig.streams.listing = {listed(ComponentClass::data, 0x0050), listed(ComponentClass::subtitle, 0x0060), listed(ComponentClass::video, 0x0100),
        listed(ComponentClass::teletext, 0x0160), listed(ComponentClass::teletext, pid), listed(ComponentClass::teletext, 0x0160)};

    CHECK(rig.sessions.availability(30).has_value());
    auto lease = rig.sessions.acquire(30);
    REQUIRE(lease.has_value());
    CHECK(rig.diagnostics.count(DiagnosticLevel::debug, "teletext.session") >= 2);

    rig.streams.state_of(30)->push(testing::service_stream(pid));
    REQUIRE(lease.value()->cache().wait_for_change(0, 5s));
    rig.streams.state_of(30)->end(StreamEnd::source_ended);
    REQUIRE(lease.value()->wait_until_finished(5s));
    CHECK(lease.value()->stats().assembly.pages == 2);
    CHECK(rig.streams.opens == 1);
}

TEST_CASE("A programme map that comes after several quiet reads still gives the PID, and nothing is decided before it", "[teletext][sessions]")
{
    Rig rig;
    rig.pids.undescribed = {30};
    auto pending = std::async(std::launch::async, [&] { return rig.sessions.acquire(30); });
    REQUIRE(eventually([&] { return rig.streams.opens == 1; }));
    const auto state = rig.streams.state_of(30);
    REQUIRE(looked(*state));
    REQUIRE(looked(*state));
    CHECK(pending.wait_for(0ms) == std::future_status::timeout);

    {
        const std::scoped_lock lock(state->mutex);
        state->listed = {listed(ComponentClass::audio, 0x0101), listed(ComponentClass::teletext, pid)};
    }
    auto lease = pending.get();

    REQUIRE(lease.has_value());
    state->push(testing::service_stream(pid));
    REQUIRE(lease.value()->cache().wait_for_change(0, 5s));
}

TEST_CASE("Two requests for a channel the line-up holds with no components share one stream and one session", "[teletext][sessions]")
{
    Rig rig;
    rig.pids.undescribed = {30};
    rig.streams.listing = {listed(ComponentClass::video, 0x0100), listed(ComponentClass::teletext, pid)};
    rig.streams.hold(30);
    auto first = std::async(std::launch::async, [&] { return rig.sessions.acquire(30); });
    REQUIRE(eventually([&] { return rig.streams.entered == 1; }));
    const auto seen = rig.clock.reads();
    auto second = std::async(std::launch::async, [&] { return rig.sessions.acquire(30); });
    REQUIRE(waits_for_opening(rig.clock, seen));

    rig.streams.release(30);
    auto one = first.get();
    auto other = second.get();

    REQUIRE(one.has_value());
    REQUIRE(other.has_value());
    CHECK(&**one == &**other);
    CHECK(rig.streams.opens == 1);
    CHECK(rig.sessions.size() == 1);
}

TEST_CASE("A read that throws while the PID is learned frees the channel for the next request", "[teletext][sessions]")
{
    Rig rig;
    rig.pids.undescribed = {30};
    rig.streams.fail_reads = true;

    CHECK_THROWS_AS(rig.sessions.acquire(30), std::runtime_error);
    CHECK(rig.sessions.size() == 0);
    CHECK_FALSE(rig.streams.state_of(30)->alive.load());

    rig.streams.fail_reads = false;
    rig.streams.listing = {listed(ComponentClass::teletext, pid)};
    const auto lease = rig.sessions.acquire(30);

    REQUIRE(lease.has_value());
    CHECK(rig.streams.opens == 2);
}

TEST_CASE("A channel the line-up describes is opened with no read of its programme map, and one it describes without teletext stays refused", "[teletext][sessions]")
{
    Rig rig;
    rig.streams.listing = {listed(ComponentClass::video, 0x0100)};

    const auto described = rig.sessions.acquire(7);
    const auto without = rig.sessions.acquire(20);

    REQUIRE(described.has_value());
    REQUIRE_FALSE(without.has_value());
    CHECK(without.error() == TeletextOpenError::absent);
    CHECK(rig.streams.opens == 1);
}

TEST_CASE("A channel the line-up holds with no components is absent once its programme map lists no teletext", "[teletext][sessions]")
{
    Rig rig;
    rig.pids.undescribed = {30};
    rig.streams.listing = {listed(ComponentClass::video, 0x0100), listed(ComponentClass::audio, 0x0101)};

    const auto refused = rig.sessions.acquire(30);

    REQUIRE_FALSE(refused.has_value());
    CHECK(refused.error() == TeletextOpenError::absent);
    CHECK(rig.streams.opens == 1);
    CHECK_FALSE(rig.streams.state_of(30)->alive.load());
    CHECK(rig.sessions.size() == 0);
    CHECK(rig.diagnostics.last_message("teletext.session") == "The programme map of channel 30 lists 2 components and no teletext.");
    CHECK(rig.diagnostics.count(DiagnosticLevel::warning) == 0);
}

TEST_CASE("A channel the line-up holds with no components has no signal when no programme map comes in the open wait", "[teletext][sessions]")
{
    Rig rig;
    rig.pids.undescribed = {30};
    auto pending = std::async(std::launch::async, [&] { return rig.sessions.acquire(30); });
    REQUIRE(eventually([&] { return rig.streams.entered == 1 && rig.streams.opens == 1; }));
    REQUIRE(looked(*rig.streams.state_of(30)));

    rig.clock.advance(limits().open_wait + 1ms);
    const auto refused = pending.get();

    REQUIRE_FALSE(refused.has_value());
    CHECK(refused.error() == TeletextOpenError::no_signal);
    CHECK(rig.diagnostics.count(DiagnosticLevel::warning) == 1);
    CHECK(rig.sessions.size() == 0);
    CHECK_FALSE(rig.streams.state_of(30)->alive.load());
}

TEST_CASE("A channel the line-up holds with no components has no signal when its stream ends before a programme map", "[teletext][sessions]")
{
    Rig rig;
    rig.pids.undescribed = {30};
    auto pending = std::async(std::launch::async, [&] { return rig.sessions.acquire(30); });
    REQUIRE(eventually([&] { return rig.streams.opens == 1; }));
    rig.streams.state_of(30)->end(StreamEnd::source_ended);

    const auto refused = pending.get();

    REQUIRE_FALSE(refused.has_value());
    CHECK(refused.error() == TeletextOpenError::no_signal);
    CHECK(rig.diagnostics.last_message("teletext.session") == "The reception of channel 30 ended before its programme map came, so its teletext was not opened.");
    CHECK(rig.sessions.size() == 0);
}

TEST_CASE("A channel whose stream cannot be opened is refused as the stream says when its teletext is learned", "[teletext][sessions]")
{
    Rig rig;
    rig.pids.undescribed = {30};
    rig.streams.refusal = ChannelOpenError::tuner_busy;

    const auto refused = rig.sessions.acquire(30);

    REQUIRE_FALSE(refused.has_value());
    CHECK(refused.error() == TeletextOpenError::tuner_busy);
    CHECK(rig.sessions.size() == 0);
}

namespace {

/// @brief An observer that reads the table it reports on, once the table has started to replace the session it reports.
/// @details The table looks the channel up again only after it let go of the old session, and destroys that session, which waits for
/// this call, after its lock; a table that destroyed it under the lock would never come to the look-up.
class ReadingObserver final : public application::teletext::TeletextSessionObserver {
public:
    /// @brief Makes an observer.
    /// @param pids The line-up the table looks channels up in.
    explicit ReadingObserver(const FixedPids& pids) : pids_(pids) {}

    /// @inheritdoc
    void ended(const TeletextSessionReport&) override
    {
        ++entered;
        const bool replaced = eventually([this] { return pids_.lookups.load() >= 2; });
        if (const TeletextSessions* const held = table.load(); held != nullptr && replaced) {
            static_cast<void>(held->size());
            read = true;
        }
    }

    /// @brief The table the observer reads; set by the case.
    std::atomic<TeletextSessions*> table{nullptr};
    /// @brief How many reports the observer took.
    std::atomic<int> entered{0};
    /// @brief Whether the observer read the table once the session was being replaced.
    std::atomic<bool> read{false};

private:
    /// @brief The line-up the table looks channels up in.
    const FixedPids& pids_;
};

} // namespace

TEST_CASE("A session that is still ending is destroyed outside the table lock, so its observer may read the table", "[teletext][sessions]")
{
    ScriptedStreams streams;
    FixedPids pids;
    ReadingObserver observer(pids);
    testing::RecordingDiagnostics diagnostics;
    const SystemSteadyClock clock;
    TeletextSessions sessions(streams, pids, clock, limits(), observer, diagnostics);
    observer.table = &sessions;
    REQUIRE(sessions.acquire(7).has_value());

    streams.state_of(7)->end(StreamEnd::source_ended);
    REQUIRE(eventually([&] { return observer.entered.load() == 1; }));

    CHECK(sessions.acquire(7).has_value());
    CHECK(observer.read.load());
    observer.table = nullptr;
}

TEST_CASE("A session writes its opening at Info and a normal end at Info", "[teletext][sessions][diagnostics]")
{
    using application::DiagnosticLevel;
    Rig rig;
    auto lease = rig.sessions.acquire(7);
    REQUIRE(lease.has_value());
    CHECK(rig.diagnostics.count(DiagnosticLevel::info, "teletext.session") == 1);

    rig.streams.state_of(7)->end(StreamEnd::source_ended);
    REQUIRE(lease.value()->wait_until_finished(5s));

    CHECK(rig.diagnostics.count(DiagnosticLevel::info, "teletext.session") == 2);
    CHECK(rig.diagnostics.count(DiagnosticLevel::warning) == 0);
    CHECK(rig.diagnostics.last_message("teletext.session").find("channel 7") != std::string::npos);
}

TEST_CASE("Whoever sees a session finished finds its end line written and its report given", "[teletext][sessions][diagnostics]")
{
    using application::DiagnosticLevel;
    for (int round = 0; round < 200; ++round) {
        Rig rig;
        auto lease = rig.sessions.acquire(7);
        REQUIRE(lease.has_value());
        rig.streams.state_of(7)->end(StreamEnd::source_ended);
        REQUIRE(lease.value()->wait_until_finished(5s));

        CHECK(rig.diagnostics.count(DiagnosticLevel::info, "teletext.session") == 2);
        CHECK(rig.reports.count() == 1);
    }
}

TEST_CASE("A session that fell behind or went silent ends with a warning", "[teletext][sessions][diagnostics]")
{
    using application::DiagnosticLevel;
    Rig slow;
    auto behind = slow.sessions.acquire(7);
    REQUIRE(behind.has_value());
    slow.streams.state_of(7)->end(StreamEnd::too_slow);
    REQUIRE(behind.value()->wait_until_finished(5s));

    Rig quiet(limits(1000ms, 500ms));
    auto silent = quiet.sessions.acquire(7);
    REQUIRE(silent.has_value());
    quiet.clock.advance(600ms);
    REQUIRE(silent.value()->wait_until_finished(5s));

    CHECK(slow.diagnostics.count(DiagnosticLevel::warning, "teletext.session") == 1);
    CHECK(quiet.diagnostics.count(DiagnosticLevel::warning, "teletext.session") == 1);
}

TEST_CASE("A session that ended for want of a user says so at Debug only", "[teletext][sessions][diagnostics]")
{
    using application::DiagnosticLevel;
    Rig rig;
    {
        auto lease = rig.sessions.acquire(7);
        REQUIRE(lease.has_value());
    }

    rig.clock.advance(1500ms);

    REQUIRE(rig.reports.wait_for_count(1));
    CHECK(rig.diagnostics.count(DiagnosticLevel::debug, "teletext.session") == 1);
    CHECK(rig.diagnostics.count(DiagnosticLevel::warning) == 0);
}

TEST_CASE("An observer that throws is a warning and the end is still told", "[teletext][sessions][diagnostics]")
{
    using application::DiagnosticLevel;
    Rig rig;
    rig.reports.throws = true;
    auto lease = rig.sessions.acquire(7);
    REQUIRE(lease.has_value());

    rig.streams.state_of(7)->end(StreamEnd::source_ended);
    REQUIRE(lease.value()->wait_until_finished(5s));

    CHECK(eventually([&] { return rig.diagnostics.count(DiagnosticLevel::warning, "teletext.session") == 1; }));
}

TEST_CASE("A session that ended as idle gives its pages back", "[teletext][sessions]")
{
    Rig rig;
    const TeletextPageCache* cache = nullptr;
    {
        auto lease = rig.sessions.acquire(7);
        REQUIRE(lease.has_value());
        rig.streams.state_of(7)->push(testing::service_stream(pid));
        REQUIRE(lease.value()->cache().wait_for_change(0, 5s));
        cache = &lease.value()->cache();
        REQUIRE_FALSE(cache->keys().empty());
    }

    rig.clock.advance(1500ms);

    REQUIRE(rig.reports.wait_for_count(1));
    CHECK(cache->closed());
    CHECK(cache->keys().empty());
}

TEST_CASE("A stream that throws ends its session as failed and reports it, and the channel opens again afterwards", "[teletext][sessions]")
{
    Rig rig;
    auto lease = rig.sessions.acquire(7);
    REQUIRE(lease.has_value());

    rig.streams.state_of(7)->fail_read = true;

    REQUIRE(lease.value()->wait_until_finished(5s));
    CHECK(ended_as(*lease.value(), TeletextSessionEnd::failed));
    CHECK(lease.value()->cache().closed());
    REQUIRE(rig.reports.wait_for_count(1));
    {
        const std::scoped_lock lock(rig.reports.mutex);
        CHECK(rig.reports.reports[0].end == TeletextSessionEnd::failed);
    }
    const auto lines = rig.diagnostics.lines();
    const bool cause_written = std::ranges::any_of(lines, [](const auto& each) { return each.message.contains("fixture read failure"); });
    CHECK(cause_written);
    const auto again = rig.sessions.acquire(7);
    CHECK(again.has_value());
    CHECK(rig.streams.opens == 2);
}

TEST_CASE("A lease that outlives the table finds its session ended and reported, so nothing runs on a destroyed table", "[teletext][sessions]")
{
    ScriptedStreams streams;
    FixedPids pids;
    ManualSteadyClock clock;
    Reports reports;
    testing::RecordingDiagnostics diagnostics;
    auto sessions = std::make_unique<TeletextSessions>(streams, pids, clock, limits(), reports, diagnostics);
    auto lease = sessions->acquire(7);
    REQUIRE(lease.has_value());

    sessions.reset();

    CHECK(reports.count() == 1);
    CHECK(ended_as(*lease.value(), TeletextSessionEnd::stopped));
    CHECK(lease.value()->cache().closed());
}

namespace {

/// @brief Holds the report of an ending session until the test lets it go.
class GatedObserver final : public TeletextSessionObserver {
public:
    /// @inheritdoc
    void ended(const TeletextSessionReport&) override
    {
        ++entered;
        std::unique_lock lock(mutex);
        changed.wait(lock, [this] { return open; });
    }

    /// @brief Lets the held reports go on.
    void let_go()
    {
        {
            const std::scoped_lock lock(mutex);
            open = true;
        }
        changed.notify_all();
    }

    /// @brief How many reports the observer took.
    std::atomic<int> entered{0};
    /// @brief Guards `open`.
    std::mutex mutex;
    /// @brief Signals that `open` changed.
    std::condition_variable changed;
    /// @brief Whether the reports go on.
    bool open = false;
};

} // namespace

TEST_CASE("A request that arrives while a session is ending is not given that session", "[teletext][sessions]")
{
    ScriptedStreams streams;
    FixedPids pids;
    ManualSteadyClock clock;
    GatedObserver observer;
    testing::RecordingDiagnostics diagnostics;
    TeletextSessions sessions(streams, pids, clock, limits(), observer, diagnostics);
    auto first = sessions.acquire(7);
    REQUIRE(first.has_value());
    streams.state_of(7)->end(StreamEnd::source_ended);
    REQUIRE(eventually([&] { return observer.entered.load() == 1; }));

    // The request opens its own session meanwhile.
    auto second = std::async(std::launch::async, [&] { return sessions.acquire(7); });
    const bool answered = second.wait_for(5s) == std::future_status::ready;
    observer.let_go();

    CHECK(answered);
    auto replaced = second.get();
    REQUIRE(replaced.has_value());
    CHECK(&**replaced != &**first);
    CHECK(streams.opens.load() == 2);
}
