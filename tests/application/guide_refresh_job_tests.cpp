#include <atomic>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "../support/eventually.hpp"
#include "../support/manual_steady_clock.hpp"
#include "../support/precondition_trap.hpp"
#include "../support/recording_diagnostics.hpp"
#include "../support/recording_telemetry.hpp"
#include "application/guide_refresh_job.hpp"

using namespace qvn;
using namespace qvn::application;
using namespace std::chrono_literals;

namespace {

/// @brief Names a fixed list of carriers.
class FixedCarriers final : public CarrierSource {
public:
    /// @brief Makes the list.
    /// @param count The number of carriers.
    explicit FixedCarriers(unsigned count)
    {
        for (unsigned at = 0; at < count; ++at) {
            carriers_.push_back(std::make_shared<domain::TerrestrialMultiplex>(domain::Frequency::from_hertz(474'000'000 + at * 8'000'000ull).value(), 8'000'000u, std::nullopt));
        }
    }
    /// @inheritdoc
    [[nodiscard]] std::vector<std::shared_ptr<const domain::Multiplex>> carriers() const override { return {carriers_.begin(), carriers_.end()}; }

private:
    /// @brief The carriers.
    std::vector<std::shared_ptr<const domain::Multiplex>> carriers_;
};

/// @brief What the fakes saw, shared between them and the case.
struct Record {
    /// @brief Counts the carriers started so far; safe while a refresh runs.
    [[nodiscard]] std::size_t count()
    {
        const std::scoped_lock lock(mutex);
        return started.size();
    }

    /// @brief Guards `started`.
    std::mutex mutex;
    /// @brief The frequencies started, in order.
    std::vector<std::uint64_t> started;
    /// @brief The streams stopped.
    std::atomic<unsigned> stopped{0};
    /// @brief The leases held now.
    std::atomic<unsigned> live_leases{0};
    /// @brief The reservations asked for.
    std::atomic<unsigned> reserves{0};
    /// @brief Whether every tuner is held.
    std::atomic<bool> busy{false};
    /// @brief Whether the leases are revoked.
    std::atomic<bool> revoke{false};
    /// @brief Whether a stream refuses to start.
    std::atomic<bool> refuse_start{false};
    /// @brief Whether making a stream throws.
    std::atomic<bool> throw_on_stream{false};
    /// @brief Whether a reservation throws.
    std::atomic<bool> throw_on_reserve{false};
    /// @brief The stream whose making throws, counted from one; zero for none.
    std::atomic<int> throw_at{0};
    /// @brief The streams made.
    std::atomic<int> streams_made{0};
    /// @brief Runs when a stream is stopped.
    std::function<void()> on_stop;
};

/// @brief A lease that counts itself in the record.
class FakeLease final : public GuideTunerLease {
public:
    /// @brief Takes a lease.
    /// @param record What the fakes saw.
    explicit FakeLease(Record& record) : record_(record) { ++record_.live_leases; }

    /// @brief Gives the lease back.
    ~FakeLease() override { --record_.live_leases; }

    /// @inheritdoc
    [[nodiscard]] std::size_t tuner() const override { return 0; }

    /// @inheritdoc
    [[nodiscard]] bool revoked() const noexcept override { return record_.revoke.load(); }

private:
    /// @brief What the fakes saw.
    Record& record_;
};

/// @brief A source of tuners that answers as the record says.
class FakeTuners final : public GuideTunerSource {
public:
    /// @brief Makes the source.
    /// @param record What the fakes saw.
    explicit FakeTuners(Record& record) : record_(record) {}

    /// @inheritdoc
    std::expected<std::unique_ptr<GuideTunerLease>, LeaseError> reserve() override
    {
        ++record_.reserves;
        if (record_.throw_on_reserve) { throw std::runtime_error("reserve failure"); }
        if (record_.busy) { return std::unexpected(LeaseError::tuner_busy); }
        return std::make_unique<FakeLease>(record_);
    }

private:
    /// @brief What the fakes saw.
    Record& record_;
};

/// @brief A stream that records what it is asked to do.
class FakeStream final : public MultiplexStream {
public:
    /// @brief Makes the stream.
    /// @param record What the fakes saw.
    explicit FakeStream(Record& record) : record_(record) {}

    /// @inheritdoc
    std::expected<void, TunerError> start(const domain::Multiplex& multiplex) override
    {
        if (record_.refuse_start) { return std::unexpected(TunerError::no_signal); }
        const std::scoped_lock lock(record_.mutex);
        record_.started.push_back(multiplex.frequency().hertz());
        return {};
    }
    /// @inheritdoc
    void stop() noexcept override
    {
        ++record_.stopped;
        if (record_.on_stop) { record_.on_stop(); }
    }

private:
    /// @brief What the fakes saw.
    Record& record_;
};

/// @brief A reception that makes the streams the record asks for.
class FakeReception final : public ReceptionFactory {
public:
    /// @brief Makes the reception.
    /// @param record What the fakes saw.
    explicit FakeReception(Record& record) : record_(record) {}

    /// @inheritdoc
    std::unique_ptr<MultiplexStream> stream(std::size_t, PacketFanOut&) override
    {
        const int made = ++record_.streams_made;
        if (record_.throw_on_stream || made == record_.throw_at.load()) { throw std::runtime_error("fixture failure"); }
        return std::make_unique<FakeStream>(record_);
    }
    /// @inheritdoc
    std::unique_ptr<ServiceFilter> filter(domain::ServiceId) override { return nullptr; }

private:
    /// @brief What the fakes saw.
    Record& record_;
};

/// @brief Takes every line and stops the thread that writes one chosen site until the case lets it go.
class PausingDiagnostics final : public Diagnostics {
public:
    /// @brief Names the site to stop at.
    /// @param site The site whose line is held.
    explicit PausingDiagnostics(std::string site) : site_(std::move(site)) {}

    /// @inheritdoc
    [[nodiscard]] bool enabled(DiagnosticLevel) const noexcept override { return true; }

    /// @brief Waits until a thread is inside the held line.
    /// @param limit The longest wait in real time.
    /// @return True when a thread is inside.
    [[nodiscard]] bool until_inside(std::chrono::milliseconds limit) const
    {
        std::unique_lock lock(mutex_);
        return entered_.wait_for(lock, limit, [&] { return inside_; });
    }

    /// @brief Lets the held line be written.
    void release()
    {
        { const std::scoped_lock lock(mutex_); released_ = true; }
        open_.notify_all();
    }

protected:
    /// @inheritdoc
    void write(DiagnosticLevel, std::string_view site, std::string_view) noexcept override
    {
        if (site != site_) { return; }
        std::unique_lock lock(mutex_);
        inside_ = true;
        entered_.notify_all();
        open_.wait(lock, [&] { return released_; });
    }

private:
    /// @brief The site whose line is held.
    const std::string site_;
    /// @brief Guards the flags.
    mutable std::mutex mutex_;
    /// @brief Signalled when a thread is inside the held line.
    mutable std::condition_variable entered_;
    /// @brief Signalled when the held line is released.
    std::condition_variable open_;
    /// @brief Whether a thread is inside the held line.
    bool inside_ = false;
    /// @brief Whether the line was released.
    bool released_ = false;
};

/// @brief A refresh whose summary line can be held, to look at its state while the line is being written.
struct HeldSummary {
    /// @brief Makes the refresh.
    HeldSummary() : source(1), tuners(record), reception(record), store(16, telemetry),
        job(source, tuners, reception, store, diagnostics, clock, GuideRefreshJob::Timing{30ms, 100ms, 5ms}), letting_go{diagnostics} {}

    /// @brief Moves the clock on until the job is inside its summary line, for at most five seconds of real time.
    /// @return True when it is.
    bool until_summary()
    {
        for (int at = 0; at < 5000 && !diagnostics.until_inside(1ms); ++at) { clock.advance(1s); }
        return diagnostics.until_inside(0ms);
    }

    /// @brief Lets the summary line be written and waits for the job to end, moving its clock on a second at a time; the guard is ten seconds of real time.
    /// @return True when the job ended.
    bool finish()
    {
        diagnostics.release();
        return qvn::testing::eventually([&] {
            if (!job.status().running) { return true; }
            clock.advance(1s);
            return false;
        }, 10s, 1ms);
    }

    /// @brief Releases the held line when the case ends, so that a failed case cannot leave the job stopped inside it.
    struct LettingGo {
        /// @brief The diagnostics that hold the line.
        PausingDiagnostics& held;

        /// @brief Releases the line.
        ~LettingGo() { held.release(); }
    };

    /// @brief What the fakes saw.
    Record record;
    /// @brief The carriers.
    FixedCarriers source;
    /// @brief The tuners.
    FakeTuners tuners;
    /// @brief The reception.
    FakeReception reception;
    /// @brief Takes the counts of the store.
    qvn::testing::RecordingTelemetry telemetry;
    /// @brief Holds the line of the summary.
    PausingDiagnostics diagnostics{"guide.refresh_end"};
    /// @brief The clock of the case.
    qvn::testing::ManualSteadyClock clock;
    /// @brief The store of the guide.
    GuideStore store;
    /// @brief The refresh under test.
    GuideRefreshJob job;
    /// @brief Releases the line when the case ends.
    LettingGo letting_go;
};

/// @brief What a case needs to run a refresh.
struct Fixture {
    /// @brief Makes the refresh.
    /// @param carriers The number of carriers.
    /// @param timing The paces of the refresh.
    explicit Fixture(unsigned carriers, GuideRefreshJob::Timing timing = {30ms, 100ms, 5ms})
        : source(carriers), tuners(record), reception(record), store(16, telemetry), job(source, tuners, reception, store, diagnostics, clock, timing) {}

    /// @brief Lets the refresh end, moving its clock on a second at a time; the guard is ten seconds of real time.
    /// @return True when the refresh ended.
    bool finished()
    {
        return qvn::testing::eventually([&] {
            if (!job.status().running) { return true; }
            clock.advance(1s);
            return false;
        }, 10s, 1ms);
    }

    /// @brief Waits for the end without moving the clock, so only a stop can bring it.
    /// @return True when the refresh ended.
    bool ends_unmoved()
    {
        return qvn::testing::eventually([&] { return !job.status().running; }, 10s);
    }

    /// @brief Waits until the job has paused on its clock a number of times in all, for at most five seconds.
    /// @param times The number of pauses.
    void until_paused(std::size_t times) { REQUIRE(clock.until_paused(times)); }

    /// @brief Waits until a carrier has been started, for at most ten seconds.
    void until_started()
    {
        static_cast<void>(qvn::testing::eventually([&] { return record.count() != 0; }, 10s));
    }

    /// @brief What the fakes saw.
    Record record;
    /// @brief The carriers.
    FixedCarriers source;
    /// @brief The tuners.
    FakeTuners tuners;
    /// @brief The reception.
    FakeReception reception;
    /// @brief Takes the counts of the store.
    qvn::testing::RecordingTelemetry telemetry;
    /// @brief Takes the lines of the refresh.
    qvn::testing::RecordingDiagnostics diagnostics;
    /// @brief The clock of the case.
    qvn::testing::ManualSteadyClock clock;
    /// @brief The store of the guide.
    GuideStore store;
    /// @brief The refresh under test.
    GuideRefreshJob job;
};

} // namespace

TEST_CASE("A refresh reads each carrier of the line-up once, in order, and ends completed", "[application][guide][refresh]")
{
    Fixture fixture(3);

    REQUIRE(fixture.job.start());
    REQUIRE(fixture.finished());

    const auto status = fixture.job.status();
    CHECK(status.total == 3);
    CHECK(status.visited == 3);
    CHECK(status.skipped == 0);
    CHECK(status.outcome == GuideRefreshOutcome::completed);
    CHECK(fixture.record.started == std::vector<std::uint64_t>{474'000'000, 482'000'000, 490'000'000});
    CHECK(fixture.record.stopped == 3);
    CHECK(fixture.record.live_leases == 0);
    CHECK(fixture.diagnostics.count(DiagnosticLevel::warning) == 0);
    CHECK(fixture.diagnostics.count(DiagnosticLevel::error) == 0);
}

TEST_CASE("A refresh says how it began and how it ended, and a tuner for each carrier", "[application][guide][refresh]")
{
    Fixture fixture(3);
    static_cast<void>(fixture.store.put(GuideEvent{1, 1, domain::ServiceId(1), 1, std::chrono::sys_days(std::chrono::year(2026) / 12 / 7) + 1h, 1h, "t", ""},
        std::chrono::sys_days(std::chrono::year(2026) / 12 / 7)));

    REQUIRE(fixture.job.start());
    REQUIRE(fixture.finished());

    CHECK(fixture.diagnostics.last_message("guide.refresh") == "A guide refresh of 3 carriers began.");
    CHECK(fixture.diagnostics.last_message("guide.refresh_end") == "A guide refresh ended completed: 3 of 3 carriers read, 0 given up, 1 events held.");
    CHECK(fixture.diagnostics.count(DiagnosticLevel::debug, "guide.refresh_tuner") == 3);
    CHECK(fixture.diagnostics.count(DiagnosticLevel::info) == 2);
}

TEST_CASE("A carrier that finds every tuner held is given up after the patience, with a line for each wait", "[application][guide][refresh]")
{
    Fixture fixture(2);
    fixture.record.busy = true;

    REQUIRE(fixture.job.start());
    fixture.until_paused(1);
    REQUIRE(fixture.finished());

    const auto status = fixture.job.status();
    CHECK(status.visited == 0);
    CHECK(status.skipped == 2);
    CHECK(status.outcome == GuideRefreshOutcome::completed);
    CHECK(fixture.record.started.empty());
    CHECK(fixture.record.reserves > 2);
    CHECK(fixture.diagnostics.count(DiagnosticLevel::debug, "guide.refresh_patience") == 2);
    CHECK(fixture.diagnostics.count(DiagnosticLevel::trace, "guide.refresh_wait") > 0);
    CHECK(fixture.diagnostics.count(DiagnosticLevel::warning) == 0);
}

TEST_CASE("A stop while every tuner is held ends the refresh at once and counts no carrier", "[application][guide][refresh]")
{
    Fixture fixture(3, {30ms, 20s, 5ms});
    fixture.record.busy = true;
    REQUIRE(fixture.job.start());
    fixture.until_paused(1);

    fixture.job.request_stop();

    REQUIRE(fixture.ends_unmoved());
    const auto status = fixture.job.status();
    CHECK(status.outcome == GuideRefreshOutcome::interrupted);
    CHECK(status.visited == 0);
    CHECK(status.skipped == 0);
}

TEST_CASE("A tuner taken away during the reading is let go at once, the carrier is given up and the line says why", "[application][guide][refresh]")
{
    Fixture fixture(1, {5s, 100ms, 5ms});
    REQUIRE(fixture.job.start());
    fixture.until_started();

    fixture.record.revoke = true;

    REQUIRE(fixture.finished());
    CHECK(fixture.job.status().outcome == GuideRefreshOutcome::completed);
    CHECK(fixture.job.status().skipped == 1);
    CHECK(fixture.job.status().visited == 0);
    CHECK(fixture.record.stopped == 1);
    CHECK(fixture.record.live_leases == 0);
    CHECK(fixture.diagnostics.count(DiagnosticLevel::debug, "guide.refresh_revoked") == 1);
}

TEST_CASE("A stop request ends the refresh promptly as interrupted, closes the stream and counts the carrier it cut as neither read nor given up", "[application][guide][refresh]")
{
    Fixture fixture(4, {5s, 100ms, 5ms});
    REQUIRE(fixture.job.start());
    fixture.until_started();
    fixture.until_paused(1);

    fixture.job.request_stop();

    REQUIRE(fixture.ends_unmoved());
    const auto status = fixture.job.status();
    CHECK(status.outcome == GuideRefreshOutcome::interrupted);
    CHECK(status.visited == 0);
    CHECK(status.skipped == 0);
    CHECK(fixture.record.count() == 1);
    CHECK(fixture.record.stopped == 1);
    CHECK(fixture.record.live_leases == 0);
    CHECK(fixture.diagnostics.last_message("guide.refresh_end") == "A guide refresh ended interrupted: 0 of 4 carriers read, 0 given up, 0 events held.");
}

TEST_CASE("A refresh cannot start twice or over an empty line-up, and a refusal is remembered until the next start", "[application][guide][refresh]")
{
    Fixture running(1, {5s, 100ms, 5ms});
    Fixture empty(0);

    REQUIRE(running.job.start());
    const auto again = running.job.start();
    const auto none = empty.job.start();

    REQUIRE_FALSE(again);
    CHECK(again.error() == GuideRefreshStartError::already_running);
    CHECK(running.job.status().start_refusal == GuideRefreshStartError::already_running);
    REQUIRE_FALSE(none);
    CHECK(none.error() == GuideRefreshStartError::empty_lineup);
    CHECK(empty.job.status().start_refusal == GuideRefreshStartError::empty_lineup);
    CHECK(running.diagnostics.last_message("guide.refresh_refused") == "A guide refresh was not started: guide.refresh_running.");
    CHECK(empty.diagnostics.last_message("guide.refresh_refused") == "A guide refresh was not started: guide.refresh_empty_lineup.");
    running.job.request_stop();
    REQUIRE(running.finished());
    REQUIRE(running.job.start());
    CHECK_FALSE(running.job.status().start_refusal.has_value());
    running.job.request_stop();
}

TEST_CASE("A refresh runs again after one has ended, with its counts from zero", "[application][guide][refresh]")
{
    Fixture fixture(2);
    fixture.record.refuse_start = true;
    REQUIRE(fixture.job.start());
    REQUIRE(fixture.finished());
    REQUIRE(fixture.job.status().skipped == 2);
    fixture.record.refuse_start = false;

    REQUIRE(fixture.job.start());
    REQUIRE(fixture.finished());

    const auto status = fixture.job.status();
    CHECK(status.visited == 2);
    CHECK(status.skipped == 0);
    CHECK(fixture.record.count() == 2);
    CHECK(fixture.diagnostics.count(DiagnosticLevel::warning, "guide.refresh_gave_up") == 1);
}

TEST_CASE("Carriers that do not lock are given up with one warning for the whole refresh and a line for each", "[application][guide][refresh]")
{
    Fixture fixture(3);
    fixture.record.refuse_start = true;

    REQUIRE(fixture.job.start());
    REQUIRE(fixture.finished());

    CHECK(fixture.job.status().skipped == 3);
    CHECK(fixture.job.status().outcome == GuideRefreshOutcome::completed);
    CHECK(fixture.diagnostics.count(DiagnosticLevel::warning) == 1);
    CHECK(fixture.diagnostics.last_message("guide.refresh_gave_up") == "A guide refresh gave up 3 carriers that did not lock and 0 that failed.");
    CHECK(fixture.diagnostics.count(DiagnosticLevel::debug, "guide.refresh_lock") == 3);
    CHECK(fixture.record.live_leases == 0);
}

TEST_CASE("A carrier whose reception faults is given up and the refresh goes on with the next", "[application][guide][refresh]")
{
    Fixture fixture(5);
    fixture.record.throw_at = 3;

    REQUIRE(fixture.job.start());
    REQUIRE(fixture.finished());

    const auto status = fixture.job.status();
    CHECK(status.outcome == GuideRefreshOutcome::completed);
    CHECK(status.visited == 4);
    CHECK(status.skipped == 1);
    CHECK(fixture.record.started == std::vector<std::uint64_t>{474'000'000, 482'000'000, 498'000'000, 506'000'000});
    CHECK(fixture.record.live_leases == 0);
    CHECK(fixture.diagnostics.last_message("guide.refresh_carrier") == "A carrier was given up on a fault: fixture failure.");
    CHECK(fixture.diagnostics.last_message("guide.refresh_gave_up") == "A guide refresh gave up 0 carriers that did not lock and 1 that failed.");
}

TEST_CASE("A fault outside any carrier ends the refresh as failed and writes an error", "[application][guide][refresh]")
{
    Fixture fixture(2);
    fixture.record.throw_on_reserve = true;

    REQUIRE(fixture.job.start());
    REQUIRE(fixture.finished());

    CHECK(fixture.job.status().outcome == GuideRefreshOutcome::failed);
    CHECK(fixture.diagnostics.count(DiagnosticLevel::error, "guide.refresh_failed") == 1);
    CHECK(fixture.diagnostics.last_message("guide.refresh_failed") == "A guide refresh failed: reserve failure.");
    CHECK(fixture.diagnostics.last_message("guide.refresh_end").starts_with("A guide refresh ended failed:"));
    CHECK(fixture.record.live_leases == 0);
}

TEST_CASE("A refresh that failed can be started again and runs", "[application][guide][refresh]")
{
    Fixture fixture(2);
    fixture.record.throw_on_reserve = true;
    REQUIRE(fixture.job.start());
    REQUIRE(fixture.finished());
    fixture.record.throw_on_reserve = false;

    REQUIRE(fixture.job.start());
    REQUIRE(fixture.finished());

    CHECK(fixture.job.status().outcome == GuideRefreshOutcome::completed);
    CHECK(fixture.job.status().visited == 2);
}

TEST_CASE("The dwell is measured on the clock the job was given, not on the clock of the system", "[application][guide][refresh][clock]")
{
    Fixture fixture(1, {5s, 100ms, 5ms});
    REQUIRE(fixture.job.start());
    fixture.until_started();
    fixture.until_paused(1);

    // Four of five seconds pass; it still waits.
    fixture.clock.advance(4s);
    fixture.until_paused(2);
    CHECK(fixture.job.status().running);
    fixture.clock.advance(1s);

    REQUIRE(fixture.finished());
    CHECK(fixture.job.status().visited == 1);
}

TEST_CASE("The patience is measured on the clock the job was given, and a carrier is given up when it runs out", "[application][guide][refresh][clock]")
{
    Fixture fixture(1, {30ms, 10s, 5ms});
    fixture.record.busy = true;
    REQUIRE(fixture.job.start());
    fixture.until_paused(1);

    CHECK(fixture.job.status().running);
    CHECK(fixture.record.reserves == 1);
    fixture.clock.advance(10s);

    REQUIRE(fixture.finished());
    CHECK(fixture.job.status().skipped == 1);
    CHECK(fixture.diagnostics.count(DiagnosticLevel::debug, "guide.refresh_patience") == 1);
}

TEST_CASE("A request to stop wakes a wait at once, however long the step between looks", "[application][guide][refresh][clock]")
{
    Fixture fixture(1, {60s, 100ms, 60s});
    REQUIRE(fixture.job.start());
    fixture.until_started();
    fixture.until_paused(1);

    fixture.job.request_stop();

    REQUIRE(fixture.ends_unmoved());
    CHECK(fixture.job.status().outcome == GuideRefreshOutcome::interrupted);
}

TEST_CASE("The carriers given up are counted by cause and told once at the end, a lock failure and a fault apart", "[application][guide][refresh]")
{
    Fixture fixture(3);
    fixture.record.throw_at = 2;
    fixture.record.refuse_start = true;

    REQUIRE(fixture.job.start());
    REQUIRE(fixture.finished());

    CHECK(fixture.job.status().skipped == 3);
    CHECK(fixture.diagnostics.last_message("guide.refresh_gave_up") == "A guide refresh gave up 2 carriers that did not lock and 1 that failed.");
    CHECK(fixture.diagnostics.count(DiagnosticLevel::warning, "guide.refresh_gave_up") == 1);
}

TEST_CASE("A refresh whose poll is zero is refused as a violated precondition", "[application][guide][refresh][precondition]")
{
    const qvn::testing::PreconditionTrap trap;
    const FixedCarriers carriers(1);
    Record record;
    FakeTuners tuners(record);
    FakeReception reception(record);
    qvn::testing::RecordingTelemetry telemetry;
    qvn::testing::RecordingDiagnostics diagnostics;
    const qvn::testing::ManualSteadyClock clock;
    const GuideStore store(1, telemetry);

    CHECK_THROWS_AS(GuideRefreshJob(carriers, tuners, reception, store, diagnostics, clock, {30ms, 100ms, 0ms}), qvn::testing::PreconditionViolation);
    CHECK_NOTHROW(GuideRefreshJob(carriers, tuners, reception, store, diagnostics, clock, {30ms, 100ms, 1ms}));
}

TEST_CASE("Destroying a running refresh stops it and gives the tuner back", "[application][guide][refresh]")
{
    Record record;
    {
        const FixedCarriers carriers(2);
        FakeTuners tuners(record);
        FakeReception reception(record);
        qvn::testing::RecordingTelemetry telemetry;
        qvn::testing::RecordingDiagnostics diagnostics;
        const qvn::testing::ManualSteadyClock clock;
        const GuideStore store(16, telemetry);
        GuideRefreshJob job(carriers, tuners, reception, store, diagnostics, clock, {10s, 100ms, 5ms});
        REQUIRE(job.start());
        static_cast<void>(qvn::testing::eventually([&] { return record.count() != 0; }, 10s));
        CHECK(record.live_leases == 1);
    }
    CHECK(record.stopped == 1);
    CHECK(record.live_leases == 0);
}

TEST_CASE("Every refusal and outcome has a code", "[application][guide][refresh]")
{
    CHECK(code_of(GuideRefreshStartError::already_running) == "guide.refresh_running");
    CHECK(code_of(GuideRefreshStartError::empty_lineup) == "guide.refresh_empty_lineup");
    CHECK(code_of(GuideRefreshStartError::worker_unavailable) == "guide.refresh_worker_unavailable");
    CHECK(code_of(GuideRefreshOutcome::none) == "none");
    CHECK(code_of(GuideRefreshOutcome::completed) == "completed");
    CHECK(code_of(GuideRefreshOutcome::interrupted) == "interrupted");
    CHECK(code_of(GuideRefreshOutcome::failed) == "failed");
}

TEST_CASE("A refresh that read its carriers is not finished while its summary line is being written", "[application][guide][refresh][ordering]")
{
    HeldSummary held;
    REQUIRE(held.job.start());

    REQUIRE(held.until_summary());

    CHECK(held.job.status().running);
    CHECK(held.job.status().outcome == GuideRefreshOutcome::none);
    REQUIRE(held.finish());
    CHECK(held.job.status().outcome == GuideRefreshOutcome::completed);
    CHECK(held.job.status().visited == 1);
}

TEST_CASE("A refresh that was stopped is not finished while its summary line is being written", "[application][guide][refresh][ordering]")
{
    HeldSummary held;
    REQUIRE(held.job.start());
    REQUIRE(held.clock.until_paused(1));

    held.job.request_stop();

    REQUIRE(held.until_summary());
    CHECK(held.job.status().running);
    CHECK(held.job.status().outcome == GuideRefreshOutcome::none);
    REQUIRE(held.finish());
    CHECK(held.job.status().outcome == GuideRefreshOutcome::interrupted);
}

TEST_CASE("A refresh that failed is not finished while its summary line is being written", "[application][guide][refresh][ordering]")
{
    HeldSummary held;
    held.record.throw_on_reserve = true;
    REQUIRE(held.job.start());

    REQUIRE(held.until_summary());

    CHECK(held.job.status().running);
    CHECK(held.job.status().outcome == GuideRefreshOutcome::none);
    REQUIRE(held.finish());
    CHECK(held.job.status().outcome == GuideRefreshOutcome::failed);
}

TEST_CASE("A stop that comes after the last carrier was read leaves the refresh completed", "[application][guide][refresh]")
{
    Fixture fixture(2);
    std::atomic<int> stops{0};
    fixture.record.on_stop = [&] {
        if (++stops == 2) { fixture.job.request_stop(); }
    };

    REQUIRE(fixture.job.start());
    REQUIRE(fixture.finished());

    const auto status = fixture.job.status();
    CHECK(status.visited == 2);
    CHECK(status.outcome == GuideRefreshOutcome::completed);
}

TEST_CASE("A stop that comes while carriers remain ends the refresh as interrupted", "[application][guide][refresh]")
{
    Fixture fixture(3);
    fixture.record.on_stop = [&] { fixture.job.request_stop(); };

    REQUIRE(fixture.job.start());
    REQUIRE(fixture.finished());

    const auto status = fixture.job.status();
    CHECK(status.visited == 1);
    CHECK(status.outcome == GuideRefreshOutcome::interrupted);
}