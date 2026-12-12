#include <atomic>
#include <chrono>
#include <memory>
#include <thread>

#include <catch2/catch_test_macros.hpp>

#include "../support/event_log.hpp"
#include "../support/scan_rounds.hpp"
#include "fake_backend.hpp"

using namespace qvntuner;
using namespace std::chrono_literals;

namespace {

class Lineups final : public Sink<LineupEvent> {
public:
    void deliver(const LineupEvent&) noexcept override { ++heard; }
    std::atomic<unsigned> heard{0};
};

} // namespace

TEST_CASE("A subscriber of a session that never scanned hears the scan and then the line-up of the scans that follow", "[session][events][wake]")
{
    const auto state = std::make_shared<qvn::testing::FakeBackendState>();
    qvn::testing::ScanRounds rounds(state);
    auto session = qvn::testing::session_from(qvn::testing::dependencies_for(state));
    const auto log = std::make_shared<qvn::testing::EventLog>();
    const auto typed = std::make_shared<Lineups>();
    const auto all = session.subscribe(log);
    const auto lineups = session.subscribe_to<LineupEvent>(typed);
    REQUIRE(all.has_value());
    REQUIRE(lineups.has_value());
    CHECK(rounds.until_heard(session, [&] { REQUIRE(session.start_scan("one").has_value()); }, [&] { return log->scan_then_lineup() && typed->heard.load() >= 1; }));
}

TEST_CASE("One subscriber closing leaves the others heard, and a subscriber after the last one closed wakes the watcher again", "[session][events][wake]")
{
    const auto state = std::make_shared<qvn::testing::FakeBackendState>();
    qvn::testing::ScanRounds rounds(state);
    auto session = qvn::testing::session_from(qvn::testing::dependencies_for(state));
    const auto start = [&] { REQUIRE(session.start_scan("one").has_value()); };
    const auto first = std::make_shared<qvn::testing::EventLog>();
    const auto second = std::make_shared<qvn::testing::EventLog>();
    auto leaving = session.subscribe(first);
    auto staying = session.subscribe(second);
    REQUIRE(leaving.has_value());
    REQUIRE(staying.has_value());
    REQUIRE(rounds.until_heard(session, start, [&] { return first->scan_then_lineup() && second->scan_then_lineup(); }));

    leaving->cancel();
    CHECK_FALSE(leaving->active());
    const auto heard_by_first = first->count(EventKind::scan);
    const auto heard_by_second = second->count(EventKind::scan);
    REQUIRE(rounds.until_heard(session, start, [&] { return second->count(EventKind::scan) > heard_by_second; }));
    CHECK(first->count(EventKind::scan) == heard_by_first);

    staying->cancel();
    // Past one period of the watcher, so it sleeps again.
    std::this_thread::sleep_for(400ms);
    const auto third = std::make_shared<qvn::testing::EventLog>();
    const auto late = session.subscribe(third);
    REQUIRE(late.has_value());
    CHECK(rounds.until_heard(session, start, [&] { return third->scan_then_lineup(); }));
}